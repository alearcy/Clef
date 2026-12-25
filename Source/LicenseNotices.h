#pragma once
// D125: the text of Window > Licenses: Clef's own licence and the notices of everything it is built from. The full
// licence texts ship in the repository (LICENSE.md) and, for Verovio and Bravura, inside the app bundle
// (Contents/Resources/verovio). Keep this list in step with cmake/fetch-dependencies.sh.
#include <juce_core/juce_core.h>

namespace composer::licenseNotices
{
inline juce::String licenses()
{
    return juce::String::fromUTF8(R"NOTICE(Clef
Copyright (C) Alessandro Arcidiaco
Licensed under the GNU Affero General Public License, version 3 (AGPL-3.0-or-later).
This program comes with ABSOLUTELY NO WARRANTY. It is free software: you may redistribute it and modify it under
the terms of the licence. The complete licence is in LICENSE.md and the source code is at
https://github.com/alearcy/Clef

Clef is built from the following open-source software.

----------------------------------------------------------------------
JUCE
https://juce.com
Dual-licensed under the GNU Affero General Public License v3 and the commercial JUCE licence. Clef uses it under
the AGPLv3. The JUCE modules also contain third-party code (among others zlib, libpng, libjpeg, FLAC, Ogg Vorbis
and the Steinberg VST3 SDK, under their own permissive or open-source licences); the complete inventory is
JUCE.spdx.json in the JUCE repository.

----------------------------------------------------------------------
Tracktion Engine
https://github.com/Tracktion/tracktion_engine
Copyright (C) Tracktion Software Corporation
Dual-licensed under the GNU General Public License v3 (or later) and a commercial licence. Clef uses it under the
GPLv3. It includes some third-party code from other open-source projects.

----------------------------------------------------------------------
Verovio
https://www.verovio.org
Copyright (C) the Verovio authors, RISM Digital Center
Licensed under the GNU Lesser General Public License v3. It engraves the printed score. Its source is at
https://github.com/rism-digital/verovio and the licence texts (COPYING, COPYING.LESSER) are in the app bundle
under Contents/Resources/verovio. It is loaded as a separate library (Contents/Frameworks), which you may replace
with your own build of the same version.
Its Leipzig music font is licensed under the SIL Open Font License 1.1.

----------------------------------------------------------------------
Bravura
https://github.com/steinbergmedia/bravura
Copyright (C) 2015, Steinberg Media Technologies GmbH, with Reserved Font Name "Bravura".
Licensed under the SIL Open Font License, Version 1.1 (https://openfontlicense.org). The music font of the score
lane. The licence text (OFL.txt) is in the app bundle under Contents/Resources/verovio.

----------------------------------------------------------------------
ARA SDK (Audio Random Access)
https://github.com/Celemony/ARA_SDK
Copyright (C) Celemony Software GmbH
Licensed under the Apache License, Version 2.0 (https://www.apache.org/licenses/LICENSE-2.0). "ARA" is a
trademark of Celemony Software GmbH.

----------------------------------------------------------------------
melatonin_blur
https://github.com/sudara/melatonin_blur
MIT License. Copyright (c) 2023 Sudara Williams

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of
the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

----------------------------------------------------------------------
Demucs 4.1.0
https://github.com/adefossez/demucs
MIT License

Copyright (c) Meta Platforms, Inc. and affiliates.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

Clef ports the parts of Demucs around its network to C++ (Source/Demucs.cpp) and runs the six-stem network
(htdemucs_6s, https://huggingface.co/adefossez/HTDemucs-6s) exported to ONNX. The pages of the weights state no
licence of their own; the network was trained on MUSDB18, which is for non-commercial use, and 800 other songs.

----------------------------------------------------------------------
Dettato 2.0.1
https://github.com/kobimusic/dettato
Copyright 2026 KobiMusic. Licensed under the Apache License, Version 2.0
(https://www.apache.org/licenses/LICENSE-2.0). This product includes software and model weights developed by
KobiMusic (https://github.com/kobimusic/dettato, https://huggingface.co/kobimusic). Clef ports parts of Dettato's
Python code to C++ (modified: Source/Dettato*.cpp) and runs its networks exported to ONNX. The instrument grouper
was trained partly on recordings licensed for non-commercial research (MUSDB18, IRMAS).

----------------------------------------------------------------------
ONNX Runtime 1.27.0
https://github.com/microsoft/onnxruntime
MIT License. Copyright (c) Microsoft Corporation. Its third-party notices (ThirdPartyNotices.txt) are in the app
bundle, in Contents/Resources/onnxruntime.

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of
the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
)NOTICE");
}
}
