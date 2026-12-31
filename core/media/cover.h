/* cover.h - a JPEG as a PNG of a given size */
#pragma once
#include "util/util.h"
/* The unit's Qt is known to show a PNG that comes over 127.0.0.1 (as in Homebrew); whether it has a reader for JPEG is not. So the picture is
 * decoded here, cut to the shape that is wanted, and packed as a PNG without compression: it goes no further than this unit. 0 ok */
int cover_png(const u8 *jpeg, u32 n, int w, int h, st_buf *out);
