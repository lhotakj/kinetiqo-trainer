# Third-party notices

## antplus-rs

Kinetiqo Trainer's ANT+ USB bridge uses the `antplus-rs` Rust library from
[leapingfrogs/antplus-rs](https://github.com/leapingfrogs/antplus-rs), pinned to
commit `d35978b8a921e3c1190ead1b39842f81bd1ecff3`.

The library is dual-licensed under the MIT License or Apache License, Version
2.0. See the upstream repository for the complete license texts. Its USB
transport uses `rusb` with vendored libusb.

## Inter Font

Kinetiqo Trainer bundles the **Inter** font family (`fonts/Inter-*.ttf`,
version 4.1) from [rsms/inter](https://github.com/rsms/inter) /
[Google Fonts](https://fonts.google.com/specimen/Inter), licensed under the
SIL Open Font License, Version 1.1 (`fonts/LICENSE.txt`).

## OpenSSL

The Android builder compiles and statically links OpenSSL 3.5.10's `libcrypto`
for the supported Android ABIs. OpenSSL 3.5 is licensed under the Apache
License, Version 2.0. See the [OpenSSL license](https://www.openssl.org/source/license.html)
and [OpenSSL source releases](https://github.com/openssl/openssl/releases).
