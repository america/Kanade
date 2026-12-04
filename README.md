# Kanade

自作の日本語入力です。Linux(fcitx5)と Android で動きます。

## Linux

CMake、GoogleTest、fcitx5 の開発ファイルが要ります。

```sh
scripts/fetch_mozc_data.sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j4
sudo cmake --install build
fcitx5 -d -r
```

fcitx5 の設定で「Kanade」を足します。

## Android

Android SDK・NDK と、上の1行目で取るデータが要ります。arm64、Android 8.0 以上。

```sh
android/app/build-apk.sh
adb install -r build/android-app/kanade.apk
```

## ライセンス

コードは BSD 3-Clause(`LICENSE`)。辞書 `data/SKK-JISYO.L` は GPL v2 以降(`data/COPYING`)。ほかは `THIRD_PARTY_LICENSES.md`。
