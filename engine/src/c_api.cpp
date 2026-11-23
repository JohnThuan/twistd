#include <cstring>
#include <string>

#include "twistd/cube.hpp"
#include "twistd/twistd_c.h"
#include "twistd/twophase.hpp"

namespace {

void copy_msg(const std::string& msg, char* out, int len) {
    if (!out || len <= 0) return;
    std::strncpy(out, msg.c_str(), static_cast<size_t>(len - 1));
    out[len - 1] = '\0';
}

}  // namespace

extern "C" {

long long twistd_init(double* build_ms) {
    const auto& s = twistd::init_tables();
    if (build_ms) *build_ms = s.build_ms;
    return static_cast<long long>(s.bytes);
}

int twistd_solve(const char* facelets, int max_length, double timeout_ms, char* out, int out_len,
                 unsigned long long* nodes, char* err_msg, int err_len) {
    if (!facelets || !out) return TWISTD_ERR_MALFORMED;
    twistd::FaceletError err;
    std::string why;
    auto cube = twistd::from_facelets(facelets, &err, &why);
    if (!cube) {
        copy_msg(why, err_msg, err_len);
        return err == twistd::FaceletError::kMalformed ? TWISTD_ERR_MALFORMED
                                                       : TWISTD_ERR_UNSOLVABLE;
    }
    twistd::SolveOptions opts;
    if (max_length > 0) opts.max_length = max_length;
    if (timeout_ms > 0) opts.timeout_ms = timeout_ms;
    auto r = twistd::solve(*cube, opts);
    if (nodes) *nodes = r.nodes;
    if (!r.found) return TWISTD_ERR_NOT_FOUND;
    std::string s = twistd::format_moves(r.moves);
    if (static_cast<int>(s.size()) + 1 > out_len) return TWISTD_ERR_BUFFER;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return static_cast<int>(r.moves.size());
}

int twistd_apply(const char* facelets, const char* moves, char* out) {
    twistd::FaceletError err;
    auto cube = twistd::from_facelets(facelets ? facelets : "", &err, nullptr);
    if (!cube) return err == twistd::FaceletError::kMalformed ? TWISTD_ERR_MALFORMED
                                                              : TWISTD_ERR_UNSOLVABLE;
    auto seq = twistd::parse_moves(moves ? moves : "");
    if (!seq) return TWISTD_ERR_MALFORMED;
    for (int m : *seq) cube->apply_move(m);
    std::string s = twistd::to_facelets(*cube);
    std::memcpy(out, s.c_str(), 55);
    return 0;
}

const char* twistd_version(void) { return "0.1.0"; }

}  // extern "C"
