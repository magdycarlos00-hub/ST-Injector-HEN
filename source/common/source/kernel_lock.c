/*
Copyright (C) 2026 ItsJokerZz

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.
*/

#ifdef __PROSPERO__

#include <pthread.h>
#include <sched.h>

static pthread_t lock_owner;
static int lock_held;
static int lock_depth;
static int lock_armed;

__attribute__((constructor)) static void kernel_lock_arm(void) {
  if (pthread_self())
    __atomic_store_n(&lock_armed, 1, __ATOMIC_RELEASE);
}

static void kernel_lock(void) {
  pthread_t self = pthread_self();

  if (__atomic_load_n(&lock_held, __ATOMIC_ACQUIRE) &&
      pthread_equal(lock_owner, self)) {
    lock_depth++;
    return;
  }

  int expected = 0;

  while (!__atomic_compare_exchange_n(&lock_held, &expected, 1, 0,
                                      __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
    expected = 0;
    sched_yield();
  }

  lock_owner = self;
  lock_depth = 1;
}

static void kernel_unlock(void) {
  if (--lock_depth)
    return;

  __atomic_store_n(&lock_held, 0, __ATOMIC_RELEASE);
}

#define LOCKED(name)                                                           \
  long __real_##name(long, long, long, long, long, long);                      \
  long __wrap_##name(long a, long b, long c, long d, long e, long f) {         \
    if (!__atomic_load_n(&lock_armed, __ATOMIC_ACQUIRE))                       \
      return __real_##name(a, b, c, d, e, f);                                  \
                                                                               \
    kernel_lock();                                                             \
    long result = __real_##name(a, b, c, d, e, f);                             \
    kernel_unlock();                                                           \
    return result;                                                             \
  }

LOCKED(kernel_copyin)
LOCKED(kernel_copyout)
LOCKED(kernel_dynlib_dlsym)
LOCKED(kernel_dynlib_entry_addr)
LOCKED(kernel_dynlib_find_handle)
LOCKED(kernel_dynlib_fini_addr)
LOCKED(kernel_dynlib_handle)
LOCKED(kernel_dynlib_init_addr)
LOCKED(kernel_dynlib_mapbase_addr)
LOCKED(kernel_dynlib_obj)
LOCKED(kernel_dynlib_path)
LOCKED(kernel_dynlib_resolve)
LOCKED(kernel_get_proc)
LOCKED(kernel_get_proc_file)
LOCKED(kernel_get_proc_filedesc)
LOCKED(kernel_get_proc_jaildir)
LOCKED(kernel_get_proc_rootdir)
LOCKED(kernel_get_proc_thread)
LOCKED(kernel_get_proc_ucred)
LOCKED(kernel_get_qaflags)
LOCKED(kernel_get_root_vnode)
LOCKED(kernel_get_ucred_attrs)
LOCKED(kernel_get_ucred_authid)
LOCKED(kernel_get_ucred_caps)
LOCKED(kernel_get_ucred_prison)
LOCKED(kernel_get_ucred_rgid)
LOCKED(kernel_get_ucred_ruid)
LOCKED(kernel_get_ucred_svgid)
LOCKED(kernel_get_ucred_svuid)
LOCKED(kernel_get_ucred_uid)
LOCKED(kernel_get_vmem_entry)
LOCKED(kernel_get_vmem_protection)
LOCKED(kernel_getchar)
LOCKED(kernel_getint)
LOCKED(kernel_getlong)
LOCKED(kernel_getshort)
LOCKED(kernel_iommu_copyin)
LOCKED(kernel_iommu_setchar)
LOCKED(kernel_iommu_setint)
LOCKED(kernel_iommu_setlong)
LOCKED(kernel_iommu_setshort)
LOCKED(kernel_mprotect)
LOCKED(kernel_overlap_sockets)
LOCKED(kernel_proc_copyin)
LOCKED(kernel_proc_copyout)
LOCKED(kernel_proc_getchar)
LOCKED(kernel_proc_getint)
LOCKED(kernel_proc_getlong)
LOCKED(kernel_proc_getpaddr)
LOCKED(kernel_proc_getshort)
LOCKED(kernel_proc_setchar)
LOCKED(kernel_proc_setint)
LOCKED(kernel_proc_setlong)
LOCKED(kernel_proc_setshort)
LOCKED(kernel_set_proc_jaildir)
LOCKED(kernel_set_proc_rootdir)
LOCKED(kernel_set_qaflags)
LOCKED(kernel_set_ucred_attrs)
LOCKED(kernel_set_ucred_authid)
LOCKED(kernel_set_ucred_caps)
LOCKED(kernel_set_ucred_prison)
LOCKED(kernel_set_ucred_rgid)
LOCKED(kernel_set_ucred_ruid)
LOCKED(kernel_set_ucred_svgid)
LOCKED(kernel_set_ucred_svuid)
LOCKED(kernel_set_ucred_uid)
LOCKED(kernel_set_vmem_protection)
LOCKED(kernel_setchar)
LOCKED(kernel_setint)
LOCKED(kernel_setlong)
LOCKED(kernel_setshort)
LOCKED(mdbg_copyin)
LOCKED(mdbg_copyout)
LOCKED(mdbg_getchar)
LOCKED(mdbg_getint)
LOCKED(mdbg_getlong)
LOCKED(mdbg_getshort)
LOCKED(mdbg_setchar)
LOCKED(mdbg_setint)
LOCKED(mdbg_setlong)
LOCKED(mdbg_setshort)

#endif
