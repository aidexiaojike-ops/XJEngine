#pragma once

#include <cstdint>

namespace XJ
{
    using XJGPUSubmissionSerial = uint64_t;

    struct XJGPUResourceLifetimeStats
    {
        XJGPUSubmissionSerial  SubmittedSerial = 0;
        XJGPUSubmissionSerial  CompletedSerial = 0;
        uint64_t PendingReleaseCount = 0;
        uint64_t InFlightReleaseCount = 0;

        uint64_t TotalReleasedCount = 0;//总释放数量
        uint64_t LastCollectedCount = 0;

        uint64_t PeakQueuedCount = 0;
        uint64_t TimelineSubmitCount = 0;
        uint64_t UploadSubmitCount = 0;
        uint64_t PendingUploadCount = 0;

        // Only dedicated VkDeviceMemory allocations awaiting release.
        uint64_t PendingMemoryBytes = 0;
        uint64_t InFlightMemoryBytes = 0;
        uint64_t PeakMemoryBytes = 0;

        uint64_t RetirementLag() const noexcept
        {
            return SubmittedSerial - CompletedSerial;
        }
    };
}
