#!/bin/bash

# 前のビルドのフォルダがあれば消す
for item in build coverage.info
do
  if [ -e "$item" ]; then
    rm -r "$item"
  fi
done

# 構成してビルドする
cmake -S . -B build || exit $?
cmake --build build || exit $?

# テストを走らせる
./build/test/runTests || exit $?
if [ -x ./build/fcitx5/runFcitx5Tests ]; then ./build/fcitx5/runFcitx5Tests || exit $?; fi
if [ -x ./build/fcitx5/runEngineTests ]; then ./build/fcitx5/runEngineTests || exit $?; fi

# カバレッジの報告(任意。lcov と genhtml があるときだけ)
# ここで失敗しても、ビルドとテストが通っていれば、スクリプトは成功にする。
if command -v lcov >/dev/null && command -v genhtml >/dev/null; then
  mkdir -p coverage_report
  rm -rf coverage_report/*
  lcov --capture --ignore-errors mismatch,inconsistent --directory ./build/test --output-file coverage.info
  lcov --remove coverage.info '/usr/*' --output-file coverage.info
  genhtml coverage.info --output-directory ./coverage_report
else
  echo "(lcov/genhtml not installed — skipping coverage report)"
fi

exit 0
