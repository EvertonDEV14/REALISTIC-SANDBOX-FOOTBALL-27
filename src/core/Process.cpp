#include "core/Process.hpp"

#include "core/Paths.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <signal.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace rsf {

namespace {
#if defined(_WIN32)
// Quotes one argument the way CommandLineToArgvW reads it back.
std::wstring quoteArg(const std::wstring& a) {
  if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
  std::wstring out = L"\"";
  size_t slashes = 0;
  for (wchar_t c : a) {
    if (c == L'\\') {
      ++slashes;
    } else if (c == L'"') {
      out.append(slashes * 2 + 1, L'\\');
      out.push_back(c);
      slashes = 0;
    } else {
      out.append(slashes, L'\\');
      out.push_back(c);
      slashes = 0;
    }
  }
  out.append(slashes * 2, L'\\');
  out.push_back(L'"');
  return out;
}
#endif
}  // namespace

bool Subprocess::supported() {
#if defined(__EMSCRIPTEN__)
  return false;
#else
  return true;
#endif
}

Subprocess::~Subprocess() {
  if (started_ && !finished_) kill();
#if defined(_WIN32)
  if (process_) CloseHandle(static_cast<HANDLE>(process_));
  process_ = nullptr;
#endif
}

bool Subprocess::start(const std::filesystem::path& program, const std::vector<std::string>& args, std::string* err) {
  if (started_) {
    if (err) *err = "Já existe um programa em execução.";
    return false;
  }
#if defined(__EMSCRIPTEN__)
  (void)program;
  (void)args;
  if (err) *err = "Programas externos não estão disponíveis nesta plataforma.";
  return false;
#elif defined(_WIN32)
  std::wstring cmd = quoteArg(program.wstring());
  for (const std::string& a : args) cmd += L" " + quoteArg(pathFromUtf8(a).wstring());
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  std::wstring exe = program.wstring();
  if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    if (err) *err = "Não foi possível iniciar o programa (código " + std::to_string(GetLastError()) + ").";
    return false;
  }
  CloseHandle(pi.hThread);
  process_ = pi.hProcess;
  started_ = true;
  return true;
#else
  std::string exe = pathToUtf8(program);
  std::vector<std::string> all{exe};
  all.insert(all.end(), args.begin(), args.end());
  std::vector<char*> argv;
  for (std::string& a : all) argv.push_back(a.data());
  argv.push_back(nullptr);
  pid_t pid = 0;
  int rc = posix_spawn(&pid, exe.c_str(), nullptr, nullptr, argv.data(), environ);
  if (rc != 0) {
    if (err) *err = "Não foi possível iniciar o programa (erro " + std::to_string(rc) + ").";
    return false;
  }
  pid_ = pid;
  started_ = true;
  return true;
#endif
}

bool Subprocess::running() {
  if (!started_ || finished_) return false;
#if defined(__EMSCRIPTEN__)
  return false;
#elif defined(_WIN32)
  HANDLE h = static_cast<HANDLE>(process_);
  if (WaitForSingleObject(h, 0) == WAIT_TIMEOUT) return true;
  DWORD code = 0;
  GetExitCodeProcess(h, &code);
  exit_ = static_cast<int>(code);
  finished_ = true;
  return false;
#else
  int status = 0;
  pid_t r = waitpid(static_cast<pid_t>(pid_), &status, WNOHANG);
  if (r == 0) return true;
  finished_ = true;
  if (r < 0) exit_ = -1;
  else if (WIFEXITED(status)) exit_ = WEXITSTATUS(status);
  else exit_ = 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
  return false;
#endif
}

void Subprocess::kill() {
  if (!started_ || finished_) return;
#if defined(_WIN32)
  TerminateProcess(static_cast<HANDLE>(process_), 1);
  WaitForSingleObject(static_cast<HANDLE>(process_), 2000);
  exit_ = 1;
#elif !defined(__EMSCRIPTEN__)
  ::kill(static_cast<pid_t>(pid_), SIGKILL);
  int status = 0;
  waitpid(static_cast<pid_t>(pid_), &status, 0);
  exit_ = 128 + SIGKILL;
#endif
  finished_ = true;
}

}  // namespace rsf
