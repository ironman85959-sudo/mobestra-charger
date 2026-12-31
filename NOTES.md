# Project ke niyam (agli baar kaam karne wale ke liye)
- Maalik Hinglish me baat karta hai. Kaam ke baad commit + push karo; push se APK build apne aap chalta hai, maalik ne kaha hai result check karne ki zaroorat nahi.
- Takkar aur goli ke niyam do jagah hain: `app/src/main/cpp/world.h` aur `server/world.js`. Dono saath badlo; `server/test.js` milata hai.
- Test: `cd server && node test.js`. Screenshot: `sh tools/shot/run.sh`.
- Models: `tools/make_models.py` (CREDITS.md dekho). `anim_data.h` haath se mat badlo.
- Renderer GLES 3 hai (`gfx.h`); city ki tables `world.h` / `world.js` me.
- Protocol version 6 (`server.js` welcome `v`, `net.h` pehla byte). Badlo to dono.
- Token ya password repo me kabhi mat likho.
