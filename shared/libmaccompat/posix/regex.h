/*
 * regex.h -- shadowing Retro68's, which cascades on `off_t`.
 *
 * The implementation is this project's BRE matcher, reached through
 * nanocompat.h. See that file for what it does and does not support:
 * REG_EXTENDED is accepted and ignored, so an ERE-only pattern finds
 * nothing rather than finding something unintended.
 */
#pragma once
#include "mactypes_compat.h"
#include "nanocompat.h"
