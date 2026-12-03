# Deploying twistd on GKE

```
            Internet
               │
     L4 LoadBalancer (Service)
               │
   ┌───────────┼───────────┐        HPA: 2-10 pods at 60% CPU
   ▼           ▼           ▼        PDB: never fewer than 1 during drains
 pod (zone a) pod (zone b) pod ...  1 vCPU / 1 GiB each, spread across zones
   │  FastAPI → C++ engine (ctypes)
   │
   └── /metrics/prometheus ──► Managed Prometheus ──► recording rules + alerts
                                                  └──► Cloud Monitoring dashboard
```

## Design decisions

| Decision | Why |
|---|---|
| **1 vCPU pods, 1 solver thread** | Solves are CPU-bound and single-threaded. Small pods scale in fine steps, and Autopilot bills per pod, so idle cores cost nothing. |
| **requests == limits** | Guaranteed QoS (no CPU throttling surprises), and the app reads its cgroup CPU quota to size its thread pool. |
| **HPA on CPU at 60%** | CPU tracks load almost 1:1 here. The 40% headroom absorbs spikes while new pods start. Scale-up can double every 15 s; scale-down waits 5 min to avoid flapping. |
| **`MAX_PENDING=16` load shedding** | Past ~16 in-flight solves per pod, the extra requests get a fast `503 Retry-After` instead of waiting in a growing queue. This bounds p99 while the HPA catches up. |
| **Histograms, not per-pod percentiles** | You can't average p99s across pods. Each pod exports bucket counts; the rules sum buckets fleet-wide, then take `histogram_quantile`. |
| **Probes + preStop sleep** | The startup probe covers table building. On rollout, preStop keeps a pod serving for 5 s so the load balancer stops routing to it before it drains. `maxUnavailable: 0` keeps capacity flat during deploys. |
| **Zone spread + PDB** | Losing a zone or draining nodes for upgrades never takes the service down. |
| **Hardened pod** | Non-root, read-only root filesystem, all Linux capabilities dropped, seccomp `RuntimeDefault`. |
| **In-cluster load test Job** | The load generator runs on its own node, so it can't steal CPU from the servers. That was the bug in local testing (see [docs/LOADTEST.md](../../docs/LOADTEST.md)). |

## Runbook

The `preStop: sleep` hook needs Kubernetes 1.30+ (current GKE versions qualify).

Prereqs: a GCP project with billing, the [gcloud CLI](https://cloud.google.com/sdk/docs/install), and `kubectl` (`gcloud components install kubectl`).

```bash
export PROJECT_ID=your-project REGION=us-east1
gcloud config set project $PROJECT_ID
gcloud services enable container.googleapis.com artifactregistry.googleapis.com \
    cloudbuild.googleapis.com monitoring.googleapis.com

# 1. Image registry + build in the cloud (no local Docker)
gcloud artifacts repositories create twistd --repository-format=docker --location=$REGION
gcloud builds submit --config deploy/gke/cloudbuild.yaml --substitutions=_REGION=$REGION

# 2. Autopilot cluster (Managed Prometheus is on by default)
gcloud container clusters create-auto twistd --region=$REGION
gcloud container clusters get-credentials twistd --region=$REGION

# 3. Deploy
cd deploy/gke
kubectl kustomize . | sed "s/PROJECT_ID/$PROJECT_ID/g; s/us-east1/$REGION/g" | kubectl apply -f -
kubectl -n twistd rollout status deploy/twistd
kubectl -n twistd get svc twistd          # wait for EXTERNAL-IP

curl -X POST http://EXTERNAL_IP/solve -H 'content-type: application/json' \
  -d '{"cube": "DRLUUBFBRBLURRLRUBLRDDFDLFUFUFFDBRDUBRUFLLFDDBFLUBLRBD"}'

# 4. Load test from inside the cluster, and watch it autoscale
sed "s/PROJECT_ID/$PROJECT_ID/g; s/us-east1/$REGION/g" loadtest-job.yaml | kubectl -n twistd apply -f -
kubectl -n twistd get hpa twistd --watch           # in another terminal
kubectl -n twistd logs -f job/twistd-loadtest

# 5. Dashboard (PromQL over Managed Prometheus)
gcloud monitoring dashboards create --config-from-file=dashboard.json

# 6. CLEAN UP when you're done, or it keeps billing
gcloud container clusters delete twistd --region=$REGION
gcloud artifacts repositories delete twistd --location=$REGION
```

Cost: an Autopilot cluster bills for the pods' CPU/memory while they run, plus a cluster
management fee (GKE's free tier credit covers one cluster). Check current pricing, and
delete the cluster after a demo. New accounts get free trial credit.

To get alert notifications, attach a notification channel to the alerts in
Cloud Monitoring → Alerting (they're defined in `rules.yaml`).
