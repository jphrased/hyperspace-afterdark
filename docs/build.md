# Building v0.1.0

Use Linux x86-64 or WSL2 with Git, GCC, Python 3, Pillow with RAQM, curl and xz. The commands below start in a directory containing this repository as hyperspace-afterdark. The upstream setup script downloads the vendor tools and checks their pins. Review it before running.

~~~sh
git clone https://github.com/charlesvestal/fm1-base.git
cd fm1-base
git checkout a40f9e8d9f907b8fb741e09f60bc1379c7a21ae1
git submodule update --init bsp
bash tools/setup_toolchain.sh --only jieli,ac79-sdk
cd ..
cp -R hyperspace-afterdark/app AFTERDARK-FM1
python3 fm1-base/tools/build.py AFTERDARK-FM1 --host
mkdir -p proof
AFTERDARK-FM1/build/host/afterdark_host hyperspace-afterdark/tests/controls.txt proof
AFTERDARK-FM1/build/host/afterdark_host hyperspace-afterdark/tests/stage.txt proof
python3 fm1-base/tools/build.py AFTERDARK-FM1
sha256sum AFTERDARK-FM1/build/afterdark.fwsc
~~~

The board support revision is 5e54988edf17cb2c189de1c1abbfcbbc92541824. The original development build used the pinned JieLi 20260730.1 compiler and AC79 SDK commit d179b4484759423312073f5fbb232501aa491047. It used the default build command without a release flag. No vendor toolchain or SDK checkout is bundled.

The released package was built locally. Its build ID is E19DB0E9. The build hashes source bytes including line endings and fm1.toml. For that reason app/fm1.toml retains the upstream template links used by the original build. The public firmware.json uses the corrected repository links and screenshot from docs/catalog.toml. Replacing fm1.toml with the catalog version in a verification build yielded B6E3479D. The application binaries differed only in those four build ID bytes.

The linker reported a 208,004-byte application and 452,544 of 475,136 bytes of SRAM allocated. The remaining 22,592 bytes include an 8,192-byte reserve. This is a static build report. The simulator passed the control script and the stage script, including preset wrap, SHOW and wake. It cannot establish real-time behavior on the board.

Keep firmware backups, device records and local SDK files outside the repository.
