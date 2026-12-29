#include "stream.hpp"
#include "spectrum.hpp"
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>

constexpr auto header = "sample_800hz,x_g,y_g,z_g";

void save(const std::vector<Sample>& data) {
    std::cout.precision(12);
    std::cout << header << '\n';
    for (size_t i=0; i<data.size(); ++i) {
        auto [x,y,z] = data[i];
        std::cout << i << ',' << x << ',' << y << ',' << z << '\n';
    }
}

std::vector<Sample> load(const char* path) {
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in,line) || (line != header && line != std::string(header)+"\r"))
        throw std::runtime_error("Expected ShaftScope 800 Hz CSV");
    std::vector<Sample> data;
    while (std::getline(in,line)) {
        std::istringstream row(line);
        size_t index;
        Sample s{};
        if (!(row >> index) || index != data.size() || index >= 480000)
            throw std::runtime_error("Sample gap or recording exceeds ten minutes");
        for (double& v : s) {
            if (row.get()!=',' || !(row>>v) || !std::isfinite(v) || std::abs(v)>16.5)
                throw std::runtime_error("Invalid acceleration");
        }
        if (!(row>>std::ws).eof()) throw std::runtime_error("Unexpected CSV fields");
        data.push_back(s);
    }
    if (in.bad()) throw std::runtime_error("Read failed");
    return data;
}

double speed(const char* arg) {
    std::string s(arg);
    size_t used;
    double rpm = std::stod(s,&used);
    if (used!=s.size() || !(rpm>=300 && rpm<=11000))
        throw std::runtime_error("Expected 300–11000 RPM");
    return rpm/60;
}

int main(int argc, char** argv) try {
    std::string cmd = argc>1 ? argv[1] : "";
    if (cmd=="stream" && argc==4) {
        stream(argv[2],speed(argv[3]),std::string(argv[2])=="fixture" ? 36*rate : 0);
    } else if (cmd=="capture" && argc==3) {
        save(capture(argv[2], rate*10));
    } else if (cmd=="demo" && argc==3) {
        double hz = speed(argv[2]);
        std::mt19937 gen(13);
        std::normal_distribution<double> noise(0,.004);
        std::vector<Sample> data;
        for (unsigned i=0; i<rate*10; ++i) {
            double t = tau*i/rate;
            data.push_back({.12*sin(hz*t)+noise(gen), .04*sin(2*hz*t)+noise(gen),
                            1+.08*sin(93*t)+noise(gen)});
        }
        save(data);
    } else if (cmd=="compare" && argc==6) {
        double a = speed(argv[3]), b = speed(argv[5]);
        if (std::abs(a-b)<2.5) throw std::runtime_error("Separate speeds by at least 150 RPM");
        auto first = analyze(load(argv[2])), second = analyze(load(argv[4]));
        std::cout << "band,first_hz,second_hz,first_rms_g,second_rms_g\n";
        for (int order : {1,2})
            std::cout << order << "x," << a*order << ',' << b*order << ','
                      << band(first,a*order) << ',' << band(second,b*order) << '\n';
        // Exclude rotating bands before finding the strongest shared fixed peak.
        double best = 0, fixed = 0;
        for (unsigned k=8; k<block/2-3; ++k) {
            double f = k*spacing;
            if (std::min({fabs(f-a),fabs(f-b),fabs(f-2*a),fabs(f-2*b)})<3) continue;
            double score = std::min(first[k],second[k]);
            if (score>best) { best=score; fixed=f; }
        }
        if (best>0) std::cout << "fixed_candidate," << fixed << ',' << fixed << ','
                              << band(first,fixed) << ',' << band(second,fixed) << '\n';
    } else if (cmd=="spectrum" && argc==3) {
        auto p = analyze(load(argv[2]));
        std::cout << "hz,power_g2\n";
        for (unsigned k=0; k<p.size(); ++k) std::cout << k*spacing << ',' << p[k] << '\n';
    } else {
        std::cerr << "shaftscope stream SOURCE RPM | demo RPM | capture /dev/spidev0.0 | spectrum FILE | compare FILE RPM FILE RPM\n";
        return 2;
    }
    return std::cout.flush() ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
