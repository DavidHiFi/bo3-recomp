# English UI

This branch translates the app's user-facing text to English:

- the account screens (sign up, sign in, password recovery)
- the first-run setup wizard and its messages
- the in-game options menu (F1) and the iOS settings overlay
- the GPU / disc / file error messages

The launcher already had an English mode (`launcher_language=en`); its
English/Spanish/Portuguese/Russian strings are unchanged, except that the
Spanish variants of strings shared with the rest of the UI now read English
too.

Strings are the only change: no logic, file names or folder names were touched.

Built and tested on an iPhone 13 Pro Max (iOS 26) with the v0.2.0 runtime.
