#pragma once
#include <cstdint>
#include <fstream>
#include <mutex>
#include <string>

class CSVWriter
{
public:
    explicit CSVWriter(const std::string& filename)
    {
        open(filename);
    }

    ~CSVWriter()
    {
        close();
    }

    void open(const std::string& filename)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        close(); // Close the file if it is already open
        file_.open(filename, std::ios::out | std::ios::trunc);
        if (file_.is_open())
        {
            // Write the header
            file_ << "frameID,before_frame_acq,after_frame_acq,after_save_img,after_cvt_cv\n";
            file_.flush(); // flush(): write the buffered content to the file at once
        }
    }

    bool is_open() const
    {
        return file_.is_open();
    }

    void close()
    {
        if (file_.is_open())
        {
            file_.close();
        }
    }

    // Record the nanosecond integers as they are (converted to ms in later analysis)
    void WriteRow(uint64_t frameID, long long before_frame_acq, long long after_frame_acq)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Do nothing if the file is not open
        if (!file_.is_open())
            return;
        file_ << frameID << ","
              << before_frame_acq << ","
              << after_frame_acq << "\n";
        // Flush periodically if needed (for large volumes, skip it or flush in batches)
        // file_.flush();
    }

    // Record the nanosecond integers as they are (converted to ms in later analysis)
    void WriteRow(uint64_t frameID, long long before_frame_acq, long long after_frame_acq,
                  long long after_save_img, long long after_cvt_cv)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Do nothing if the file is not open
        if (!file_.is_open())
            return;
        file_ << frameID << ","
              << before_frame_acq << ","
              << after_frame_acq << ","
              << after_save_img << ","
              << after_cvt_cv << "\n";
        // Flush periodically if needed (for large volumes, skip it or flush in batches)
        // file_.flush();
    }

private:
    std::ofstream file_;
    mutable std::mutex mutex_;
};
