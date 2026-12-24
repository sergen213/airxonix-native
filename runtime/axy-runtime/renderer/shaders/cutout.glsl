// Leaves are cut out of their picture.
void cut_out(Draw d, vec2 uv) {
    if (d.texture_id != kNoTexture && texture(PICTURE_LIGHT(d.texture_id, 2), uv).a < 0.5) discard;
}
