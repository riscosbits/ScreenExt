ScreenExt licensing and third-party notices
===========================================

ScreenExt's original code, including SecondScreen, the application,
the build tools and the ScreenExt changes to the RISC OS modules, is
licensed under the Apache License, Version 2.0 (Apache-2.0). The same
licence covers the project's original artwork and documentation.

The complete Apache licence is in Licence inside !ScreenExt and in
LICENSE at the root of the source repository. Third-party material
retains its original terms. Keep Licence and Notices with the app.

Modified modules
----------------

WimpView is a modified build of the RISC OS Open WindowManager (Wimp).
ScreenExt changes how the desktop positions and redraws windows, menus,
alerts and the iconbar on two displays. The upstream Wimp is licensed
under Apache 2.0.

Copyright 1996 Acorn Computers Ltd
Copyright 1997 Acorn Computers Ltd
Copyright 1998 Acorn Computers Ltd
Copyright 2000 Pace Micro Technology plc
Copyright 2002 Tematic Ltd
Copyright 2013 Castle Technology Ltd
Copyright 2019 RISC OS Open Ltd

BCMSoft is a modified build of RISC OS Open's BCMVideo. ScreenExt
changes the framebuffer, viewport, pointer and capture handling.
BCMVideo includes Apache 2.0 code and BSD 3-Clause material. The
BCM2835reg and DMA headers carry BSD 3-Clause notices.

Copyright 2012 Castle Technology Ltd
Copyright 2016 Castle Technology Ltd
Copyright 2018 Castle Technology Ltd

BSD 3-Clause notices
--------------------

The groups below cover BCMVideo, the BCMSupport and VCHIQ protocol
definitions, and additional RISC OS Open build headers. A header name
identifies a build input. It does not imply that the entire upstream
component is shipped as a module. Each group's terms and disclaimer
apply to all the copyright notices in that group.

BCMVideo, BCMSupport, VCHIQ and related headers
-----------------------------------------------

BCM2835, StaticWS, UART
Copyright (c) 2012, RISC OS Open Ltd
Copyright (c) 2012, Adrian Lees
All rights reserved.

BCM2835reg, BCMVideo, DMA, VCHIQ
Copyright (c) 2012, RISC OS Open Ltd
All rights reserved.

BCMSupport, DBellDevice
Copyright (c) 2016, RISC OS Open Ltd
All rights reserved.

BlendTable, RTC, RTCDevice
Copyright (c) 2013, RISC OS Open Ltd
All rights reserved.

IDEDevice
Copyright (c) 2015, RISC OS Open Ltd
All rights reserved.

MimeMap, shared
Copyright (c) 2014, RISC OS Open Ltd
All rights reserved.

VFPSupport
Copyright (c) 2010, RISC OS Open Ltd
All rights reserved.

VCHIQ
Copyright (c) 2010-2014 Broadcom. All rights reserved.
Copyright (c) 2012, RISC OS Open Ltd
Copyright (c) 2014 Raspberry Pi (Trading) Ltd. All rights reserved.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of RISC OS Open Ltd nor the names of its contributors
      may be used to endorse or promote products derived from this software
      without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.

Shared support headers
----------------------

barrier, cpuevent, init, vars
Copyright (c) 2012, Ben Avison
All rights reserved.

GPIODevice
Copyright (c) 2011, RISC OS Open Ltd
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the copyright holder nor the names of their
      contributors may be used to endorse or promote products derived from
      this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

CPU/Arch and FileCoreErr
------------------------

CPU/Arch
Copyright (c) 2009, RISC OS Open Ltd
All rights reserved.

FileCoreErr
Copyright (c) 2012, RISC OS Open Ltd
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of RISC OS Open Ltd nor the names of its contributors
      may be used to endorse or promote products derived from this software
      without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY RISC OS OPEN LTD ''AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO
EVENT SHALL RISC OS OPEN LTD BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
