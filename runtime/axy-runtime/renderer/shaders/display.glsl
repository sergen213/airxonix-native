// Display encodings. SDR pictures are sRGB values; HDR pictures are PQ (ST 2084) with BT.2020 primaries, 1 = 10000 nits.
vec3 pq(vec3 nits) { vec3 y = pow(clamp(nits / 10000, 0.0, 1.0), vec3(0.1593017578125)); return pow((0.8359375 + 18.8515625 * y) / (1 + 18.6875 * y), vec3(78.84375)); }
vec3 pq_to_nits(vec3 e) { vec3 p = pow(clamp(e, 0.0, 1.0), vec3(1 / 78.84375)); return 10000 * pow(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), vec3(1 / 0.1593017578125)); }
vec3 to_2020(vec3 c) { return mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0114, 0.8956) * c; }
