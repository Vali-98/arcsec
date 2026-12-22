# ARCSEC requirements

- Product copy must be short, literal, and functional. Never add taglines,
  slogans, marketing text, or AI-style filler.
- Ship a Mac host and Windows client as separately installable applications.
  SSH is permitted in development/build/deployment scripts only, never as a
  runtime dependency or a product connection/setup flow.
- Keep capture, codecs, transport, input, UI, and packaging in separate modules.
- Do not run desktop keyboard/pointer automation while the user is using the
  machine or watching video. Prefer headless protocol tests and off-screen UI
  rendering. Interactive input tests require explicit user authorization.
- Compile C++ as UTF-8 and use Unicode-safe strings in product UI.
- The Windows UI must be native. Do not use WebView, browser engines, HTML, or
  JavaScript. Use WPF/Fluent for the launcher and native C++/Direct3D for streaming.
- Use dark neutral button faces with light text, including hover/pressed states.
  Do not use the light blue accent as a button face.
- Keep application secrets in per-machine .env files, excluded from source and
  build archives. Retain Windows DPAPI protection and Mac owner-only permissions.
  Never log secret values. Signing/SSH private keys remain in their OS key stores.
