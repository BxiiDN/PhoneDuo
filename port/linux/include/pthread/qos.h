#ifndef PHONEDUO_LINUX_QOS_H
#define PHONEDUO_LINUX_QOS_H
#define QOS_CLASS_UTILITY 0
static inline int pthread_set_qos_class_self_np(int c, int r) { (void)c, (void)r; return 0; }
#endif
