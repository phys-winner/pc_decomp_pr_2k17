#pragma once
#include <cstdint>
#include <vector>

namespace rdvk::ssdo {
inline bool shader(uint64_t hash) {
    return hash == 0x535b800e21eed30full || hash == 0xa448d9af5b6d18abull;
}
// Add extent-ratio specialization only to the integer receiver coordinate.
// The raster position remains at pixel centres; conversion truncates AFTER
// scaling. UVs, sample taps and every other use of SV_Position stay unchanged.
inline bool specialize(const std::vector<uint32_t>& base, std::vector<uint32_t>& out) {
    if (base.size() < 5) return false;
    uint32_t float_type = 0, vec2_type = 0, bool_type = 0, int2_type = 0, conversions = 0, fetches = 0;
    size_t annotation = 0, function = 0;
    for (size_t p = 5; p < base.size();) {
        uint32_t n = base[p] >> 16, op = base[p] & 65535;
        if (!n || p + n > base.size()) return false;
        if (op == 22 && n == 3 && base[p+2] == 32) float_type = base[p+1];
        if (op == 20 && n == 2) bool_type = base[p+1];
        if (op == 23 && n == 4 && base[p+2] == float_type && base[p+3] == 2) vec2_type = base[p+1];
        if (op == 71 && !annotation) annotation = p;
        if (op == 54 && !function) function = p;
        if (op == 110) { ++conversions; int2_type = base[p+1]; } // exactly one OpConvertFToS
        if (op == 95) ++fetches; // only the two centre depth/normal OpImageFetch loads
        p += n;
    }
    if (!float_type || !vec2_type || !bool_type || !annotation || !function || conversions != 1 || fetches != 2) return false;
    uint32_t x = base[3], y = x+1, scale = x+2, coord = x+3, receiver = x+4, active = x+5;
    uint32_t fetch_index = 0;
    out.assign(base.begin(), base.begin()+5); out[3] = x+8;
    for (size_t p = 5; p < base.size();) {
        uint32_t n = base[p] >> 16, op = base[p] & 65535;
        if (p == annotation) out.insert(out.end(), {(4u<<16)|71u,x,1,4000, (4u<<16)|71u,y,1,4001, (4u<<16)|71u,active,1,4002});
        if (p == function) out.insert(out.end(), {
            (4u<<16)|50u,float_type,x,0x3f800000u,
            (4u<<16)|50u,float_type,y,0x3f800000u,
            (5u<<16)|51u,vec2_type,scale,x,y,
            (3u<<16)|49u,bool_type,active}); // stock path by default
        if (op == 110) {
            out.insert(out.end(), {(5u<<16)|133u,vec2_type,coord,base[p+3],scale});
            out.insert(out.end(), {(4u<<16)|110u,base[p+1],receiver,coord});
            // Preserve the original conversion: radius dithering also uses it.
            out.insert(out.end(), base.begin()+p, base.begin()+p+n);
        } else if (op == 95) {
            uint32_t selected = x+6+fetch_index++;
            out.insert(out.end(), {(6u<<16)|169u,int2_type,selected,active,receiver,base[p+4]});
            size_t begin = out.size();
            out.insert(out.end(), base.begin()+p, base.begin()+p+n);
            out[begin+4] = selected;
        } else out.insert(out.end(), base.begin()+p, base.begin()+p+n);
        p += n;
    }
    return true;
}
}
