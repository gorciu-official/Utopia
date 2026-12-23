#pragma once

// https://docs.riscv.org/reference/sbi/v3.0/ext-hsm.html

#define SBI_EID_HSM 0x48534D

#define SBI_HSM_HART_START 0
#define SBI_HSM_HART_STOP 1
#define SBI_HSM_HART_GET_STATUS 2
#define SBI_HSM_HART_SUSPEND 3

#define SBI_HSM_STATE_STARTED   0
#define SBI_HSM_STATE_STOPPED   1
#define SBI_HSM_STATE_START_PENDING 2
#define SBI_HSM_STATE_STOP_PENDING 3
#define SBI_HSM_STATE_SUSPENDED 4
#define SBI_HSM_STATE_SUSPEND_PENDING 5
#define SBI_HSM_STATE_RESUME_PENDING 6

// https://docs.riscv.org/reference/sbi/v3.0/ext-time.html

#define SBI_EID_SET_TIMER 0x54494D45

// https://docs.riscv.org/reference/sbi/v3.0/ext-sys-reset.html

#define SBI_EXT_SRST 0x53525354
#define SBI_EXT_SRST_RESET 0

#define SBI_SRST_RESET_TYPE_SHUTDOWN 0x00000000
#define SBI_SRST_RESET_TYPE_COLD 0x00000001
#define SBI_SRST_RESET_TYPE_WARM 0x00000002

#define SBI_SRST_RESET_REASON_NONE 0x00000000
#define SBI_SRST_RESET_REASON_SYSTEM_FAILURE 0x00000001

typedef struct {
    long error;
    long value;
} sbicall_result_t;

extern sbicall_result_t sbicall(int eid, int fid, ...);
