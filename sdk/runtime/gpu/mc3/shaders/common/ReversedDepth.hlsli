float ReversedClip(float wz, float w) {
    if (zparams.x != 0) return zparams.x * (zparams.y - (w + zparams.z));
    return wz - zparams.z * w;
}
