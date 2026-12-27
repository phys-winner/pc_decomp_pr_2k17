// VkSurfaceTransformFlagBitsKHR. Invert the clockwise clip-space rotation
// at pixel centers (positive viewport height), before any filtering.
// Zero selects the original UI / pre-rotation-disabled shader. Vulkan's
// identity bit (1) is the unturned member of the pre-rotated family.
layout(constant_id = 6) const uint s_transform = 0u;
vec2 logicalCenter(vec2 p) {
    if (s_transform == 2u) return vec2(p.y, float(s_output_height) - p.x);
    if (s_transform == 4u) return vec2(s_output_width, s_output_height) - p;
    if (s_transform == 8u) return vec2(float(s_output_width) - p.y, p.x);
    return p;
}
vec2 logicalCenter() { return logicalCenter(gl_FragCoord.xy); }
