// Darwin's quality-of-service classes for the project's shared code on Linux, which has none: a thread runs with the
// default policy whatever class it is given, as the Linux edition's threads do whatever priority the game asks for
// (darwin/dw_pthread.c). The calls succeed and change nothing.
#ifndef RS_COMPAT_PTHREAD_QOS_H
#define RS_COMPAT_PTHREAD_QOS_H

#include <pthread.h>

typedef enum {
  QOS_CLASS_USER_INTERACTIVE = 0x21,
  QOS_CLASS_USER_INITIATED = 0x19,
  QOS_CLASS_DEFAULT = 0x15,
  QOS_CLASS_UTILITY = 0x11,
  QOS_CLASS_BACKGROUND = 0x09,
  QOS_CLASS_UNSPECIFIED = 0x00,
} qos_class_t;

static inline int pthread_set_qos_class_self_np(qos_class_t qos, int relative_priority) {
  (void)qos, (void)relative_priority;
  return 0;
}

static inline int pthread_attr_set_qos_class_np(pthread_attr_t *attr, qos_class_t qos, int relative_priority) {
  (void)attr, (void)qos, (void)relative_priority;
  return 0;
}

#endif
