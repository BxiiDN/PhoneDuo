/* The restore tools' build settings on Linux: the vendored ones, less what only Apple systems have. */
#include "../../third_party/restore_config/config.h"
#undef HAVE_SO_NOSIGPIPE
#undef HAVE_NET_IF_DL_H
#define HAVE_NETPACKET_PACKET_H 1
#define HAVE_PPOLL 1
