#ifndef BOXOS_BOX_ERRORS_H
#define BOXOS_BOX_ERRORS_H

#define BOX_OK 0
#define BOX_ENOIMAGE (-100)
#define BOX_ENOSLOT (-101)
#define BOX_ENAME (-102)
#define BOX_ENORUN (-103)
#define BOX_ENOMEM (-104)
#define BOX_EBUSY (-105)
#define BOX_ELIMIT (-106)
#define BOX_ESPAWN (-107)
#define BOX_EBUILTIN (-108)

const char *box_strerror(int err);

#endif
