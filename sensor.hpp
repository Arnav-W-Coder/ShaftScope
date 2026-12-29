#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <linux/spi/spidev.h>
#include <sys/ioctl.h>
#include <unistd.h>

using Sample = std::array<double, 3>;
constexpr unsigned rate = 800;
constexpr unsigned block = 2048;

class Spi {
    int fd;
public:
    explicit Spi(const char* path) : fd(open(path, O_RDWR | O_CLOEXEC)) {
        if (fd < 0) throw std::runtime_error("Cannot open SPI device");
        uint8_t mode = SPI_MODE_3;
        if (ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0) {
            close(fd);
            throw std::runtime_error("Cannot set SPI mode 3");
        }
    }
    Spi(const Spi&) = delete;
    Spi& operator=(const Spi&) = delete;
    ~Spi() { close(fd); }

    void exchange(uint8_t* bytes, unsigned length) {
        spi_ioc_transfer tx{};
        tx.tx_buf = tx.rx_buf = reinterpret_cast<uintptr_t>(bytes);
        tx.len = length;
        tx.speed_hz = 2000000;
        tx.bits_per_word = 8;
        if (ioctl(fd, SPI_IOC_MESSAGE(1), &tx) != int(length))
            throw std::runtime_error("Incomplete SPI transfer");
    }
};

template<class Bus>
class Accelerometer {
    Bus& bus;
    uint8_t read(uint8_t reg) {
        uint8_t msg[]{uint8_t(0x80 | reg), 0};
        bus.exchange(msg, 2);
        return msg[1];
    }
    void write(uint8_t reg, uint8_t value) {
        uint8_t msg[]{reg, value};
        bus.exchange(msg, 2);
    }
public:
    explicit Accelerometer(Bus& b) : bus(b) {}
    void start() {
        if (read(0) != 0xe5) throw std::runtime_error("Expected ADXL345 device ID");
        write(0x2d, 0);    // Standby
        write(0x38, 0);    // Clear FIFO
        write(0x2c, 0x0d); // 800 Hz
        write(0x31, 0x0b); // Full resolution, +/-16 g, four-wire
        write(0x38, 0x80); // Stream mode
        write(0x2d, 8);    // Measure
    }
    void stop() { write(0x2d, 0); }

    unsigned pending() {
        unsigned count = read(0x39) & 63;
        if (count >= 32) throw std::runtime_error("FIFO full: timing uncertain, retry");
        return count;
    }
    Sample next() {
        uint8_t msg[7]{0xf2}; // Read all axes under a single chip select
        bus.exchange(msg, 7);
        Sample s{};
        for (int i = 0; i < 3; ++i) {
            int raw = msg[1+2*i] | (msg[2+2*i] << 8);
            s[i] = (raw >= 32768 ? raw - 65536 : raw) * 0.0039;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(6));
        return s;
    }
};

template<class Sink>
void acquire(const char* path, Sink accept) {
    using namespace std::chrono;
    Spi spi(path);
    Accelerometer<Spi> sensor(spi);

    sensor.start();
    try {
        auto last = steady_clock::now();
        bool running = true;
        while (running) {
            auto count = sensor.pending();
            if (steady_clock::now() - last > milliseconds(38))
                throw std::runtime_error("Sampling interrupted or sensor stalled");
            if (!count) std::this_thread::sleep_for(milliseconds(1));
            while (count-- && running) {
                running = accept(sensor.next());
                last = steady_clock::now();
            }
        }
    } catch (...) {
        try { sensor.stop(); } catch (...) {}
        throw;
    }
    sensor.stop();
}

inline std::vector<Sample> capture(const char* path, unsigned n) {
    std::vector<Sample> samples;
    samples.reserve(n);
    acquire(path, [&](Sample s) {
        samples.push_back(s);
        return samples.size() < n;
    });
    return samples;
}
