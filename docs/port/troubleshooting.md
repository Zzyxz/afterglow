# When something goes wrong

**The log** is `Data/F4SE/Plugins/Afterglow/Afterglow.log`. With Mod Organizer 2 it is in the "overwrite" folder.
`Documents/My Games/Fallout4/F4SE/Afterglow.log` says where it is, or is the log itself if the game's folder cannot be written.
No log in either place: the script extender did not load Afterglow; `f4se.log` beside it says why.

**The game stands still.** After 60 seconds without a picture the log gets lines that begin with `hang watch:` and say
where every thread stands (`F4RHI_HANGWATCH=<seconds>`, 0: off; `rhi/hitch/hang_watch.inl`).

**The ray tracing stops after a while.** Fixed after 0.4.0. The game keeps every camera that ever drew (a scope, a map) in
a list, and Afterglow took the last fitting one. Once a dead camera was last, its view fitted nothing and every pass
stopped. Now the camera has to be in use (`CameraChoose` in `f4rhi.cpp`); the log names it: `camera: the world's is entry 3 of 5`.
