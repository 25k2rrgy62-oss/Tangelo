// SPDX-License-Identifier: GPL-3.0-or-later

// What this process's threads did while a frame waited long for its picture: two looks at each
// one's time on a CPU, its time waiting for one, and its page faults that read memory back (from
// swap, or a file). It tells a frame held by work here (a shader's compile, a copy), by a full
// CPU, or by memory from one held by none of them, whose work iOS had not given yet.
#pragma once
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

class ThreadTimes {
 public:
  struct Times {
    std::string name;
    uint64_t ran_ns = 0, waited_ns = 0, faults = 0;
  };

  bool empty() const { return times_.empty(); }

  void look(const char* tasks = "/proc/self/task") {
    times_.clear();
    DIR* dir = opendir(tasks);
    if (!dir) return;
    while (const dirent* e = readdir(dir)) {
      if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
      Times t;
      char text[512];
      const std::string task = std::string(tasks) + "/" + e->d_name;
      unsigned long long ran = 0, waited = 0;
      if (!read(task + "/stat", text) || !stat(text, &t)) continue;
      if (read(task + "/schedstat", text) && sscanf(text, "%llu %llu", &ran, &waited) == 2)
        t.ran_ns = ran, t.waited_ns = waited;
      times_[atoi(e->d_name)] = std::move(t);
    }
    closedir(dir);
  }

  // The threads that ran or waited for a CPU most since `before`, a thread made since included.
  std::string since(const ThreadTimes& before) const {
    std::vector<Times> most;
    uint64_t faults = 0;
    for (const auto& [tid, now] : times_) {
      Times t = now;
      const auto it = before.times_.find(tid);
      if (it != before.times_.end()) {
        t.ran_ns -= std::min(t.ran_ns, it->second.ran_ns);
        t.waited_ns -= std::min(t.waited_ns, it->second.waited_ns);
        t.faults -= std::min(t.faults, it->second.faults);
      }
      faults += t.faults;
      if (t.ran_ns + t.waited_ns >= 1000000) most.push_back(std::move(t));
    }
    std::sort(most.begin(), most.end(), [](const Times& a, const Times& b) {
      return a.ran_ns + a.waited_ns > b.ran_ns + b.waited_ns;
    });
    if (most.size() > kNamed) most.resize(kNamed);
    std::string text = std::to_string(faults) + " faults";
    for (const Times& t : most) {
      char part[96];
      snprintf(part, sizeof part, ", %s ran %.0f waited %.0f", t.name.c_str(), t.ran_ns / 1e6, t.waited_ns / 1e6);
      text += part;
    }
    return text;
  }

 private:
  static constexpr size_t kNamed = 6;

  static bool read(const std::string& path, char (&text)[512]) {
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const ssize_t n = ::read(fd, text, sizeof text - 1);
    close(fd);
    if (n <= 0) return false;
    text[n] = '\0';
    return true;
  }

  // "TID (NAME) STATE ..." with the major faults ten fields on; a name may hold any character.
  static bool stat(const char* text, Times* t) {
    const char* open = strchr(text, '(');
    const char* close = strrchr(text, ')');
    if (!open || !close || close < open) return false;
    t->name.assign(open + 1, close);
    unsigned long long faults = 0;
    if (sscanf(close + 1, " %*c %*d %*d %*d %*d %*d %*u %*u %*u %llu", &faults) != 1) return false;
    t->faults = faults;
    return true;
  }

  std::map<int, Times> times_;
};
