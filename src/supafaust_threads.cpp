// SPDX-License-Identifier: GPL-2.0-or-later
// The SNES core's threads, with what it expects to choose their processors, which has to come after its types.
#include "mednafen/types.h"

#include "affinity.h"

#include "mednafen/mthreading/MThreading_POSIX.cpp"
