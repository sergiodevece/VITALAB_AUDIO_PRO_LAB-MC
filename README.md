# LAB-MC MULTICOLOUR · 0.1.0

LAB-MC is an experimental VITALAB Audio Pro modulation effect for macOS arm64. Its eight reorderable layers can run in series or along two parallel paths. Each layer can use chorus, flanger, phaser, tremolo, ring shifter, modulation delay, rotor cabinet, or autopan. Designed by SerxDev.

![LAB-MC editor, with eight effects arranged over two parallel paths](docs/images/lab-mc.png)

## Build and test

The independent C++20 audio engine needs CMake 3.24 or newer and a C++20 compiler. The plug-in targets have been exercised on Apple Silicon only. No binary or installer is included in this repository.

```sh
cmake -S . -B build-core -DMC_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core
ctest --test-dir build-core --output-on-failure
```

For AU and VST3, use the macOS SDK and a local checkout of [JUCE 9.0.3](https://github.com/juce-framework/JUCE/tree/be29c81492b6151c8ea8d14c840e1311963b3a83). Review the [upstream JUCE licence](https://github.com/juce-framework/JUCE/blob/be29c81492b6151c8ea8d14c840e1311963b3a83/LICENSE.md) and [third-party notices](THIRD_PARTY_NOTICES.txt) before building for distribution.

```sh
cmake -S . -B build -DJUCE_SOURCE="/path/to/JUCE" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build
ctest --test-dir build --output-on-failure
```

## Validation and limitations

The original 0.1.0 archive reported 245 core checks and a VST3 test-host pass. Its combined CTest run passed four of five tests; AU registration failed in the development harness. The author later reported successful AU validation on the studio Mac. An installed AU was matched to the candidate by hash. These are separate observations. Pluginval did not complete, and neither broad host compatibility nor listening across all routes is established.

Some settings can produce output above 0 dBFS. Use headroom and monitor at a modest level. See [DSP models and limitations](docs/MODELOS.md). Third-party notices apply to their respective components; they do not grant rights to the VITALAB code.

## Copyright and JUCE

Copyright © 2026 SerxDev. The source and interface are made visible for
study and presentation. No open-source licence is granted for VITALAB's
own code or artwork. Public visibility, including GitHub's viewing and
forking features, does not otherwise grant permission to reuse, modify
or redistribute that material.

JUCE is a separate dependency and is not included here. Anyone building
the plug-in must obtain JUCE and comply with the applicable terms.
[JUCE 9 Starter](https://juce.com/legal/juce-9-licence/) is a no-cost
option for eligible users. Third-party components retain their own terms.
