#include "machine.hpp"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
using namespace jwm;

constexpr auto help = R"(JWM — регистровая виртуальная машина

  jwm run файл.asm|файл.jwb [параметры]
  jwm asm файл.asm -o файл.jwb
  jwm disasm файл.jwb [-o файл.asm]
  jwm check файл.asm|файл.jwb

Параметры run
  --trace         инструкции, значения регистров, исключения и сборки
  --gc-log        журнал сборок мусора
  --gc-stress     сборка перед каждым выделением
  --stats         статистика исполнения
  --heap=N        ячеек в одном полупространстве (65536)
  --max-steps=N   предел инструкций (10000000)
  --max-depth=N   предел кадров вызовов (4096)
)";

struct UsageError : std::runtime_error { using runtime_error::runtime_error; };

std::uint64_t positive(std::string_view flag, std::uint64_t max) {
    auto s = flag.substr(flag.find('=') + 1);
    std::uint64_t n;
    auto end = s.data() + s.size();
    auto result = std::from_chars(s.data(), end, n);
    if (result.ec != std::errc{} || result.ptr != end || n == 0 || n > max)
        throw UsageError("ожидалось число от 1 до " + std::to_string(max) + " для " + std::string(flag));
    return n;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw FormatError("не удалось открыть файл");
    std::string content;
    char buffer[8192];
    while (in.read(buffer, sizeof(buffer)) || in.gcount()) {
        content.append(buffer, in.gcount());
        if (content.size() > max_file) throw FormatError("файл больше 8 МиБ");
    }
    if (in.bad()) throw FormatError("ошибка чтения файла");
    return content;
}

void save(const std::string& input, const std::string& path, const std::string& data) {
    if (path.empty()) {
        std::cout << data;
        return;
    }
    if (std::filesystem::exists(path) && std::filesystem::equivalent(input, path))
        throw UsageError("исходный файл совпадает с выходным");
    std::ofstream out(path, std::ios::binary);
    out.write(data.data(), data.size());
    out.close();
    if (!out) throw FormatError("не удалось записать " + path);
}

void execute(int argc, char** argv) {
    if (argc < 3) throw UsageError("укажите команду и имя файла");
    std::string command = argv[1], file = argv[2], output;
    if (command != "run" && command != "asm" && command != "disasm" && command != "check")
        throw UsageError("неизвестная команда " + command);
    Options options;
    for (int i = 3; i < argc; ++i) {
        std::string flag = argv[i];
        if ((command == "asm" || command == "disasm") && flag == "-o" && i + 1 < argc && output.empty()) {
            output = argv[++i];
            continue;
        }
        if (command != "run") throw UsageError("неверный параметр " + flag);
        if (flag == "--trace") options.trace = true;
        else if (flag == "--gc-log") options.gc_log = true;
        else if (flag == "--gc-stress") options.stress = true;
        else if (flag == "--stats") options.stats = true;
        else if (flag.starts_with("--heap=")) options.heap = Id(positive(flag, 4194304));
        else if (flag.starts_with("--max-depth=")) options.max_depth = Id(positive(flag, 65536));
        else if (flag.starts_with("--max-steps=")) options.max_steps = positive(flag, UINT64_MAX);
        else throw UsageError("неизвестный параметр " + flag);
    }
    if (command == "asm" && output.empty()) throw UsageError("укажите -o файл.jwb");
    auto data = read_file(file);
    if (command == "asm") {
        save(file, output, encode(assemble(data)));
        return;
    }
    bool binary = file.ends_with(".jwb") || data.starts_with("JWM");
    auto program = binary ? decode(data) : assemble(data);
    if (command == "check") {
        std::cout << "OK functions=" << program.functions.size() << " classes=" << program.classes.size() << '\n';
    } else if (command == "disasm") {
        save(file, output, listing(program));
    } else {
        run(program, options, std::cin, std::cout, std::cerr);
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 1 || std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h") {
        std::cout << help;
        return 0;
    }
    try {
        execute(argc, argv);
    } catch (const UsageError& e) {
        std::cerr << e.what() << "\n" << help;
        return 64;
    } catch (const jwm::RuntimeError& e) {
        std::cerr << argv[2] << ": " << e.what() << '\n';
        return 1;
    } catch (const std::exception& e) {
        std::cerr << (argc > 2 ? argv[2] : "jwm") << ": " << e.what() << '\n';
        return 2;
    }
}
