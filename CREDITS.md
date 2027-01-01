# 3D models (sab CC0 / public domain)
- Textures: ambientCG (ambientcg.com), CC0, github.com/itz019/tls-textures se
- Characters, furniture, box: KayKit by Kay Lousberg (kaylousberg.com)
- Ghar ke tukde aur ped-patthar: Building Kit aur Nature Kit by Kenney (kenney.nl)
- Bandookein: Ultimate Gun Pack by Quaternius (quaternius.com)

## Car
- "Car Concept" (c) Khronos Group / glTF-Sample-Assets, CC BY 4.0, https://github.com/KhronosGroup/glTF-Sample-Assets. Triangle kam karke aur rang badal kar use kiya.

## Naye assets (sab CC0)
- Character aur animations: Quaternius "Universal Base Characters" aur "Universal Animation Library", github.com/Dallolz/moorfall-assets se
- Ped, ghaas, jhaadi, patthar aur furniture: Quaternius "Stylized Nature MegaKit" aur "Furniture Pack", github.com/tilakpatell/tilakverse-assets se
- HDRI aasmaan: Poly Haven "Kloofendal 48d Partly Cloudy (Pure Sky)", github.com/zuujis-cc0/polyhaven-hdris-pure-skies se

`tools/make_models.py <folder>`: folder me `moorfall-assets/`, `tilakverse-assets/` (upar wale repo) aur `sky.hdr` rakho.
`tools/base_models.bin`: ghar ke tukde, bandook, tambu jaise purane models (Kenney, KayKit, Quaternius).
`sh tools/shot/run.sh`: bina phone ke game ke screenshot.
- SMG, sniper, chaaku aur scope: Quaternius Ultimate Gun Pack (tools/make_guns.py -> app/src/main/assets/guns.bin)

- `app/src/main/assets/city.webp`: project owner ki di hui reference sheets se kaati gayi textures (`tools/make_city.py`).

## Japan map
- Sakura, gate aur pahaad: Polygonal Mind models, CC0, github.com/ToxSam/cc0-models-Polygonal-Mind (`tools/add_japan.py`)
- Town map: "Stylized Little Japanese Town Street" (https://sketchfab.com/3d-models/stylized-little-japanese-town-street-200fc33b8a2b4da98e71590feeb255a8) by Michał Solarek, CC BY 4.0. Format badla aur textures ek atlas me jode (`tools/add_town.py`).
