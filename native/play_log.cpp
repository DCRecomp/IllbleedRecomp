// SPDX-License-Identifier: MIT
#include "ib/play_log.hpp"

#include <algorithm>
#include <cstdio>
#include <system_error>

namespace ib::native {

ProblemText problemText(VulkanProblem problem) {
    switch (problem) {
    case VulkanProblem::None: break;
    case VulkanProblem::NoDriver:
        return {"o Windows nao tem o Vulkan (falta o driver da placa de video)", L"o driver da placa de vídeo não tem o Vulkan",
                L"the graphics driver does not have Vulkan"};
    case VulkanProblem::OldDriver:
        return {"o Vulkan do Windows e antigo, sem a versao 1.3 (driver da placa de video)", L"o driver da placa de vídeo é antigo",
                L"the graphics driver is old"};
    case VulkanProblem::NoInstance:
        return {"o Vulkan nao iniciou (driver da placa de video)", L"o Vulkan não iniciou", L"Vulkan did not start"};
    case VulkanProblem::NoCard:
        return {"nenhuma placa de video com Vulkan 1.3", L"a placa de vídeo ou o driver não tem o Vulkan 1.3",
                L"the graphics card or its driver does not have Vulkan 1.3"};
    case VulkanProblem::NoDevice:
        return {"a placa de video nao abriu", L"a placa de vídeo não abriu", L"the graphics card did not open"};
    case VulkanProblem::NoResources:
        return {"a placa de video abriu, mas faltou um recurso para o desenho", L"faltou um recurso na placa de vídeo",
                L"the graphics card lacks something that the drawing needs"};
    case VulkanProblem::NoMemory:
        return {"a placa de video nao preparou o quadro (memoria de video)", L"faltou memória de vídeo", L"the video memory ended"};
    case VulkanProblem::CardLost:
        return {"o driver da placa de video parou ou reiniciou", L"o driver da placa de vídeo parou", L"the graphics driver stopped"};
    case VulkanProblem::NoAnswer:
        return {"a placa de video nao terminou o quadro a tempo", L"a placa de vídeo não respondeu", L"the graphics card did not answer"};
    }
    return {"nenhum", L"", L""};
}

std::wstring softwareNotice(VulkanProblem problem, bool portuguese) {
    const ProblemText text = problemText(problem);
    if (portuguese)
        return L"Desenho por software: " + std::wstring(text.portuguese) + L".\nO jogo pode ficar lento. Atualize o driver da placa de vídeo.";
    return L"Software drawing: " + std::wstring(text.english) + L".\nThe game may be slow. Update the graphics driver.";
}

std::string compilerText() {
#if defined(__clang__)
    std::string text = "Clang " + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__) + "." +
                       std::to_string(__clang_patchlevel__);
#if defined(__MINGW32__)
    text += " (portatil)";
#elif defined(_MSC_VER)
    text += " (Visual Studio)";
#endif
#elif defined(_MSC_VER)
    std::string text = "Visual Studio, MSVC " + std::to_string(_MSC_VER / 100) + "." + std::to_string(_MSC_VER % 100) + "." +
                       std::to_string(_MSC_FULL_VER % 100000);
#elif defined(__GNUC__)
    std::string text = "GCC " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__);
#else
    std::string text = "desconhecido";
#endif
#ifndef NDEBUG
    text += ", sem otimizacao de lancamento";
#endif
    return text;
}

bool keepPreviousLog(const std::filesystem::path& file, const std::filesystem::path& previous) {
    std::error_code problem;
    if (!std::filesystem::exists(file, problem)) return !problem;
    std::filesystem::rename(file, previous, problem); // replaces the one of two sessions ago
    return !problem;
}

void PlayMeter::add(const FieldSample& s) {
    ++fields_;
    slow_ += s.workUs() > DiagnosticRecording::kFieldUs;
    slowest_ = std::max(slowest_, s.workUs());
    pictures_ += s.renders;
    between_ += s.between;
    menu_ = menu_ || s.afterPause;
    sum_.emulationUs += s.emulationUs;
    sum_.soundUs += s.soundUs;
    sum_.renderWaitUs += s.renderWaitUs;
    sum_.discUs += s.discUs;
    sum_.presentUs += s.presentUs;
    sum_.otherUs += s.otherUs;
    sum_.renderUs += s.renderUs;
    sum_.cardUs += s.cardUs;
    sum_.copyUs += s.copyUs;
}

std::string PlayMeter::line(double seconds) {
    const auto each = [](int64_t us, uint64_t n) { return n ? double(us) / 1000.0 / double(n) : 0.0; };
    const uint64_t f = fields_, p = pictures_;
    char text[480];
    std::snprintf(text, sizeof text,
                  " pictures_per_s=%.1f between_per_s=%.1f work_ms=%.2f slowest_ms=%.2f slow_fields=%llu/%llu emulation_ms=%.2f sound_ms=%.2f"
                  " wait_drawing_ms=%.2f disc_ms=%.2f display_ms=%.2f other_ms=%.2f drawing_ms=%.2f card_ms=%.2f copy_ms=%.2f menu=%d",
                  seconds > 0 ? double(p) / seconds : 0.0, seconds > 0 ? double(between_) / seconds : 0.0, each(sum_.workUs(), f), double(slowest_) / 1000.0,
                  static_cast<unsigned long long>(slow_), static_cast<unsigned long long>(f), each(sum_.emulationUs, f), each(sum_.soundUs, f),
                  each(sum_.renderWaitUs, f), each(sum_.discUs, f), each(sum_.presentUs, f), each(sum_.otherUs, f), each(sum_.renderUs, p),
                  each(sum_.cardUs, p), each(sum_.copyUs, p), int(menu_));
    *this = {};
    return text;
}

} // namespace ib::native
