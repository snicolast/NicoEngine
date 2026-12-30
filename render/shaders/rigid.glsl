// Graphics input for the mixed packet. The command keeps the exact triangle
// order, even across alpha repeats, back faces and CPU-only models.
layout(std430, set=2, binding=0) readonly buffer RigidMeshes { float corners[]; };
layout(std430, set=2, binding=1) readonly buffer RigidPacket { uint words[]; };

layout(std430, set=2, binding=2) readonly buffer Expanded { uint expanded[]; };

vec3 in_pos, in_nrm, in_params, in_prev;
vec2 in_uv;
vec4 in_color;
uint in_tex, in_flags, in_replace, in_surface;

float valueAt(uint i) { return uintBitsToFloat(words[i]); }
vec3 tripleAt(uint i) { return uintBitsToFloat(uvec3(expanded[i], expanded[i+1], expanded[i+2])); }

// Match M4::vec, M4::point and resident.comp, including their roundings.
float rigidLinear(uint a, vec3 p) {
    precise float v = valueAt(a)*p.x + valueAt(a+3)*p.y + valueAt(a+6)*p.z;
    return v;
}
float rigidPoint(uint a, vec3 p) {
    precise float v = rigidLinear(a, p) + valueAt(a+9);
    return v;
}

// unpackUnorm4x8 can multiply by a rounded reciprocal. Match
// the RGBA8 fetch by using the first 24 bits of 1/255 exactly and
// adding its small remainder before the final rounding.
vec4 vertexColor(uint c) {
    vec4 bytes = vec4((uvec4(c) >> uvec4(0, 8, 16, 24)) & 255u);
    precise vec4 hi = bytes * (65793.0 / 16777216.0);
    precise vec4 v = hi + bytes * (1.0 / (255.0 * 16777216.0));
    return v;
}

void rigidInput(uint i) {
    uint c = i % 3u, cmd = words[0] + (i/3u)*4u;
    uint code = words[cmd], pose = words[cmd+1];
    if ((words[cmd+2] & 0x40000000u) == 0u) {
        // Only this path reads the compute shader's output.
        uint a = 19u*i;
        in_pos = tripleAt(a);
        in_nrm = tripleAt(a+3);
        in_uv = uintBitsToFloat(uvec2(expanded[a+6], expanded[a+7]));
        in_color = vertexColor(expanded[a+8]);
        in_tex = expanded[a+9];
        in_flags = expanded[a+10];
        in_params = tripleAt(a+11);
        in_replace = expanded[a+14];
        in_prev = tripleAt(a+15);
        in_surface = expanded[a+18];
        return;
    }

    uint corner = (code & 0x40000000u) != 0u && c != 0u ? c+1u : c;
    uint p = ((code & 0x3fffffffu) + corner)*9u;
    uint material = words[cmd+2], history = words[cmd+3];
    uint mat = words[2] + (material & 0x3fffffffu)*7u;
    bool collapsed = (material & 0x80000000u) != 0u;
    uint xyz = collapsed ? p - 9u*corner : p;
    vec3 point = vec3(corners[xyz], corners[xyz+1], corners[xyz+2]);
    vec3 n = vec3(corners[p+3], corners[p+4], corners[p+5]);
    uint a = words[1] + pose*25u;
    for (uint k = 0; k < 3; ++k) {
        precise float now = rigidPoint(a+k, point);
        precise float v = rigidLinear(a+k, n)*valueAt(a+24);
        in_pos[k] = now;
        in_nrm[k] = uintBitsToFloat(floatBitsToUint(v) ^ (code & 0x80000000u));
        if ((history & 0x80000000u) == 0u)
            in_prev[k] = valueAt(words[3] + history + 3u*c + k);
        else if (history == 0xffffffffu || (history & (1u << (collapsed ? 0u : c))) == 0u)
            in_prev[k] = now;
        else {
            precise float old = rigidPoint(a+12+k, point);
            precise float movement = now - old;
            precise float back = now - movement;
            in_prev[k] = back;
        }
    }
    in_uv = vec2(corners[p+6], corners[p+7]);
    in_color = vertexColor(words[mat]);
    in_tex = words[mat+1];
    in_flags = words[mat+2];
    in_params = vec3(corners[p+8], valueAt(mat+3), valueAt(mat+4));
    in_replace = words[mat+5];
    in_surface = words[mat+6];
}
