/*
 * Optional viewing details beside a desktop save. The world file always uses
 * save.h. Copy both files to move a world with its viewing details.
 */
#ifndef VEREDAS_WATCH_STORE_H
#define VEREDAS_WATCH_STORE_H

#include <stddef.h>

#include "watch.h"

typedef enum {
    WATCH_STORE_VALID,
    WATCH_STORE_ABSENT,
    WATCH_STORE_INVALID,
    WATCH_STORE_MISMATCH
} WatchStoreLoadResult;

typedef enum {
    WATCH_STORE_WORLD_FAILED,
    WATCH_STORE_VIEW_FAILED, /* world saved, no usable companion */
    WATCH_STORE_SAVED
} WatchStoreSaveResult;

/* Use the exact path passed to a successful world read and the resulting Sim.
 * Reads only <world_path>.view. On any result other than VALID, *out is left
 * untouched. A pending death's cause is rebuilt from the loaded chronicle,
 * else from the body saved with it. A file without that body (from before
 * 0.8.14, or a death whose fall was not kept) is as valid as one with it. */
WatchStoreLoadResult watch_store_load(const char *world_path, const Sim *world,
                                      WatchViewSnapshot *out);

/* Resolve the desktop save path once before calling, and hold the same Sim
 * and snapshot stable throughout. This function performs the world write.
 * If one already exists, the companion is staged before save_write and
 * restored on world failure. A staging failure that could leave stale
 * details in place also fails the world write. A failed companion write
 * after world success leaves the world available with no usable details.
 * Both outcomes supply a notice, as does success. A zero notice size is OK.
 *
 * Serialize writers to the same slot, including world-only writers. Readers
 * ignore .view.old and .view.tmp, so an interrupted two-file commit can lose
 * viewing details while either complete world is still usable. */
WatchStoreSaveResult watch_store_save(const char *world_path, const Sim *world,
                                      const WatchViewSnapshot *view,
                                      char *notice, size_t notice_size);

#endif
