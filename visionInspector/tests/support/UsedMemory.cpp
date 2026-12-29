#include "UsedMemory.h"

#include <stdexcept>

#include <mach/mach.h>

int64_t GetUsedMemory()
{
    task_vm_info_data_t info{};
    mach_msg_type_number_t size = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &size) != KERN_SUCCESS)
    {
        throw std::runtime_error{"Cannot read the memory of this process"};
    }

    return static_cast<int64_t>(info.phys_footprint);
}
