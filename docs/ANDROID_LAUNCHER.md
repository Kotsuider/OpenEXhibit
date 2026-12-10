# Android launcher

The Jetpack Compose launcher displays a two-column library of portrait cards.
Users unpack their own game and select a local directory. Each game has a
separate profile; resources and saves are stored separately. The engine runs
in a separate SDLActivity process.

The current filesystem backend requires an accessible local path. The launcher
uses the system directory picker and Android permissions; arbitrary cloud
document providers and direct streaming from every content URI are not supported.

## Covers

Priority: manually selected cover → `OBAConfig.json` → conventional `cover.*` →
built-in icon. Manual covers are stored in the application's private profile.

A compatible configuration can be placed in the game root:

```json
{
  "preview": "artwork/cover.webp"
}
```

WebP/PNG/JPEG images recognized by Android ImageDecoder are supported.
A WebP image renamed to `.bpfa` is also decoded by its contents; this does
not implement another engine's actual BPFA container.
The configuration is UTF-8, accepts a BOM, and is limited to 1 MiB.
Paths are relative, support `/` and `\`, and must remain inside the game root.
An unsuccessful source falls through to the next cover option.
Other OBAConfig fields, including `uif` and `arguments`, are not executed.
Example: [OBAConfig.example.json](../packaging/android/OBAConfig.example.json).

Android artwork is separate from the Sailfish icon:
[packaging/android/icons](../packaging/android/icons/README.md).
Build instructions: [Android](build/ANDROID.md).
