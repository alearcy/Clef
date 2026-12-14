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
muscriptor.cpp
https://github.com/DamRsn/muscriptor.cpp
MIT License. Copyright (c) 2026 Damien Ronssin. A port of MuScriptor (https://github.com/muscriptor/muscriptor),
MIT License. Copyright (c) 2026 Kyutai x Mirelo. It turns audio into MIDI. The model weights are not part of Clef:
they are downloaded on request and licensed CC BY-NC 4.0 (non-commercial use) by their authors.

ggml
https://github.com/ggml-org/ggml
MIT License. Copyright (c) 2023-2026 The ggml authors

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
)NOTICE")
        + juce::String::fromUTF8(R"NOTICE(
----------------------------------------------------------------------
PFFFT
Copyright (c) 2013  Julien Pommier ( pommier@modartt.com )

Based on original fortran 77 code from FFTPACKv4 from NETLIB
(http://www.netlib.org/fftpack), authored by Dr Paul Swarztrauber
of NCAR, in 1985.

As confirmed by the NCAR fftpack software curators, the following
FFTPACKv5 license applies to FFTPACKv4 sources. My changes are
released under the same terms.

FFTPACK license:

http://www.cisl.ucar.edu/css/software/fftpack5/ftpk.html

Copyright (c) 2004 the University Corporation for Atmospheric
Research ("UCAR"). All rights reserved. Developed by NCAR's
Computational and Information Systems Laboratory, UCAR,
www.cisl.ucar.edu.

Redistribution and use of the Software in source and binary forms,
with or without modification, is permitted provided that the
following conditions are met:

- Neither the names of NCAR's Computational and Information Systems
Laboratory, the University Corporation for Atmospheric Research,
nor the names of its sponsors or contributors may be used to
endorse or promote products derived from this Software without
specific prior written permission.

- Redistributions of source code must retain the above copyright
notices, this list of conditions, and the disclaimer below.

- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions, and the disclaimer below in the
documentation and/or other materials provided with the
distribution.

THIS SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING, BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE CONTRIBUTORS OR COPYRIGHT
HOLDERS BE LIABLE FOR ANY CLAIM, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS WITH THE
SOFTWARE.


PFFFT : a Pretty Fast FFT.

This file is largerly based on the original FFTPACK implementation, modified in
order to take advantage of SIMD instructions of modern CPUs.
)NOTICE");
}
}
