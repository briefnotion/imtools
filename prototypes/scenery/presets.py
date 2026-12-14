from common import Scene

PRESETS = [
    Scene("clear_morning", biome="country", day=120, hour=10.0, sun_rel_deg=35, cloud=0.12, wind=0.2, seed=3, pitch=-1, cam_h=55),
    Scene("golden_hour", biome="plains", day=170, hour=18.55, sun_rel_deg=125, cloud=0.25, wind=0.3, seed=5, pitch=4, cam_h=18),
    Scene("fog_woods", biome="woods", day=285, hour=7.2, sun_rel_deg=15, cloud=0.5, fog=0.75, autumn=0.8, seed=8, pitch=2, cam_h=14),
    Scene("snow_mountain", biome="mountain", day=20, hour=13.5, sun_rel_deg=40, cloud=0.8, precip="snow", precip_amt=0.8, snow_cover=0.95, seed=11, pitch=7, cam_h=30),
    Scene("rain_dusk", biome="country", day=240, hour=18.1, sun_rel_deg=-30, cloud=0.97, fog=0.12, precip="rain", precip_amt=0.9, wind=0.6, seed=16, pitch=2),
    Scene("night", biome="country", day=160, hour=23.2, sun_rel_deg=0, cloud=0.1, seed=3, pitch=5, cam_h=40),
]
