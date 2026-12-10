# SDL2 Android patches

Base: SDL release2.30.12, commit8236e01a9f758d15927624925c6043f84d8a261f.
Desktop/system SDL dependencies are not modified.

## GLES2 texture-scale binding cache

SDL2-gles2-scale-cache.patch marks the cached draw texture invalid at the start
of GLES2_SetTextureScaleMode. That function calls glBindTexture (including on
texture unit0) while changing filters; upstream2.30.12 does not invalidate
GLES2_RenderData.drawstate.texture there. SetCopyState binds the draw source
only when its pointer differs from the cache. A previous draw of A followed by
SetTextureScaleMode(B), then another draw of A can therefore sample B.

OpenEXhibit changes texture filters during rendering. Invalidating the binding
cache ensures that the next draw rebinds its intended source texture.

The patch is a state-cache correction, not a graphics/opcode algorithm change.
It preserves filtering, batching, frame pacing and texture reuse. Modified SDL
source is marked with an OpenEXhibit comment; SDL's existing zlib license applies.

prepare_android.py applies the tracked patch, verifies an already applied patch
idempotently, and fails on unexpected source changes. android_deps.cmake refuses
an unpatched dependency, including direct Android Studio builds.

