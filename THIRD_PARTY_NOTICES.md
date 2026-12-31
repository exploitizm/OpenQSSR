# Credits & Third-Party Notices

- OpenQSSR builds upon [VI.QSSR](https://github.com/Clippy95/VI.QSSR) by Clippy95 for the base PS5 QSSR (PSML 2b) renderer adapter, PRX export verification, and GTA VI integration.
- Automatic backport PRX SDK matching (`PT_SCE_MODULE_PARAM` SDK alignment to resolve `SCE_KERNEL_ERROR_ESDKVERSION`) is based on the analysis and fix by EmiGITs in [VI.QSSR#15](https://github.com/Clippy95/VI.QSSR/issues/15).
- Startup and executable identification code was originally adapted from [Leonida Enhanced Edition 3.3.0](https://github.com/lowbit/leonida-enhanced-edition) and VI-Patch 1.9.5. See the [original contributor credits](https://github.com/lowbit/leonida-enhanced-edition/blob/v1.2.0/README.md#credits).
- [BearSSL](https://bearssl.org/) by Thomas Pornin provides the SHA-256 implementation for module verification. Its [MIT license](third_party/bearssl/LICENSE) is included.
- The build uses the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) at revision `dfcd88c`.

Games and the `libScePsmlMfsr2b.prx` module are not distributed with this project.
