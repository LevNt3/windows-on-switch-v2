/* SPDX-License-Identifier: GPL-2.0-only */
#include "windows.h"
enum { CR_SUCCESS, CR_FAILURE = 19, CM_GETIDLIST_FILTER_PRESENT = 0x100, CM_LOCATE_DEVNODE_NORMAL = 0, CM_GET_DEVICE_INTERFACE_LIST_PRESENT = 0,
       DN_HAS_PROBLEM = 0x400, CM_DRP_SERVICE = 5, CM_DRP_CLASSGUID = 9, CM_DRP_CONFIGFLAGS = 11, CM_SETUP_DEVNODE_READY = 0, CM_SETUP_DEVNODE_RESET = 4 };
int CM_Get_Device_ID_ListA(const char *, char *, ULONG, ULONG), CM_Get_Device_Interface_ListA(GUID *, const char *, char *, ULONG, ULONG);
#define CM_Locate_DevNodeA(dev, id, how) (*(dev) = 1, (void)(id), CR_SUCCESS)
#define CM_Get_DevNode_Status(state, code, dev, how) ((void)(dev), *(code) = 28, *(state) = host_bound ? 0 : DN_HAS_PROBLEM, CR_SUCCESS)
#define CM_Set_DevNode_Registry_PropertyA(dev, what, value, bytes, how) ((void)(value))
#define CM_Setup_DevNode(dev, how) (host_bound = 1)
static int host_bound;
