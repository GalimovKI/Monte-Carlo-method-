#include <algorithm>
#include <atomic>
#include <chrono>
#include <fcntl.h>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
#include <signal.h>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

enum class CalcStatus
{
  NOT_EXIST,
  IN_PROCESS,
  COMPLETE
};

struct Circle
{
  int r_;
  int x_;
  int y_;
};

struct Frame
{
  int x1_;
  int y1_;
  int x2_;
  int y2_;
};

struct Calc
{
  CalcStatus status_;
  double     ms_;
  double     area_;
};

struct ThreadInfo
{
  int         seed;
  std::string set_name;
  int         threads;
  int         tries;
};

void invalid_command()
{
  std::cout << "<INVALID COMMAND>\n";
}

void unknown_command()
{
  std::cout << "<UNKNOWN COMMAND>\n";
}

Frame defineFrame(const Circle &circle)
{
  return {circle.x_ - circle.r_, circle.y_ - circle.r_, circle.x_ + circle.r_, circle.y_ + circle.r_};
}

void printCircle(const Circle &circle)
{
  std::cout << circle.r_ << " (" << circle.x_ << " " << circle.y_ << ") ";
}

void printFrame(const Frame &frame)
{
  std::cout << "(" << frame.x1_ << " " << frame.y1_ << ") (" << frame.x2_ << " " << frame.y2_ << ") ";
}

void printCalc(const std::string &calc_name, const Calc &calc)
{
  std::cout << std::fixed << std::setprecision(3) << calc_name << " " << calc.ms_ << " " << calc.area_ << "\n";
}

// ==================== PARSERS =====================

void parseCircle(std::istringstream &iss, std::unordered_map<std::string, Circle> &circles_map)
{
  std::string circle_name;
  int         r = 0, x = 0, y = 0;
  if (!(iss >> circle_name >> r >> x >> y) || !iss.eof() || r <= 0 ||
      circles_map.find(circle_name) != circles_map.end())
  {
    invalid_command();
    return;
  }
  circles_map[circle_name] = {r, x, y};
}

void parseSet(std::istringstream &iss, const std::unordered_map<std::string, Circle> &circles_map,
              std::unordered_map<std::string, std::vector<std::string>> &sets_map)
{
  std::string set_name;
  int         set_size = 0;
  if (!(iss >> set_name >> set_size) || set_size <= 0 || sets_map.find(set_name) != sets_map.end())
  {
    invalid_command();
    return;
  }

  std::vector<std::string> list;
  std::string              circle_name;
  for (int i = 0; i < set_size; ++i)
  {
    if (!(iss >> circle_name) || circles_map.find(circle_name) == circles_map.end())
    {
      invalid_command();
      return;
    }
    list.push_back(circle_name);
  }

  if (!iss.eof())
  {
    invalid_command();
    return;
  }

  sets_map[set_name] = std::move(list);
}

void parseShow(std::istringstream &iss, const std::unordered_map<std::string, Circle> &circles_map)
{
  std::string circle_name;
  if (!(iss >> circle_name) || !iss.eof() || circles_map.find(circle_name) == circles_map.end())
  {
    invalid_command();
    return;
  }

  printCircle(circles_map.at(circle_name));
  std::cout << "\n";
}

void parseShowSet(std::istringstream &iss, const std::unordered_map<std::string, Circle> &circles_map,
                  const std::unordered_map<std::string, std::vector<std::string>> &sets_map)
{
  std::string set_name;
  if (!(iss >> set_name) || !iss.eof() || sets_map.find(set_name) == sets_map.end())
  {
    invalid_command();
    return;
  }

  for (const auto &circle_name : sets_map.at(set_name))
    printCircle(circles_map.at(circle_name));

  std::cout << "\n";
}

void parseFrame(std::istringstream &iss, const std::unordered_map<std::string, Circle> &circles_map)
{
  std::string circle_name;
  if (!(iss >> circle_name) || !iss.eof() || circles_map.find(circle_name) == circles_map.end())
  {
    invalid_command();
    return;
  }

  const auto frame = defineFrame(circles_map.at(circle_name));
  printFrame(frame);
  std::cout << "\n";
}

void parseFrameSet(std::istringstream &iss, const std::unordered_map<std::string, Circle> &circles_map,
                   const std::unordered_map<std::string, std::vector<std::string>> &sets_map)
{
  std::string set_name;

  if (!(iss >> set_name) || !iss.eof() || sets_map.find(set_name) == sets_map.end())
  {
    invalid_command();
    return;
  }

  Frame frame{std::numeric_limits<int>::max(), std::numeric_limits<int>::max(), std::numeric_limits<int>::min(),
              std::numeric_limits<int>::min()};

  for (const auto &circle_name : sets_map.at(set_name))
  {
    const auto &circle = circles_map.at(circle_name);
    const auto  f      = defineFrame(circle);

    frame.x1_ = std::min(frame.x1_, f.x1_);
    frame.y1_ = std::min(frame.y1_, f.y1_);
    frame.x2_ = std::max(frame.x2_, f.x2_);
    frame.y2_ = std::max(frame.y2_, f.y2_);
  }

  printFrame(frame);
  std::cout << "\n";
}

// ==================== MONTE CARLO =====================

bool PointInCircles(double x, double y, const std::vector<Circle> &circles)
{
  for (const auto &c : circles)
  {
    double dx = x - c.x_;
    double dy = y - c.y_;
    if (dx * dx + dy * dy <= c.r_ * c.r_)
      return true;
  }
  return false;
}

void CountPointsInUnion(std::atomic<int> &points_in_area, int tries, int seed, const std::vector<Circle> &circles,
                        const Frame &frame)
{
  std::mt19937                           gen(seed);
  std::uniform_real_distribution<double> dist_x(frame.x1_, frame.x2_);
  std::uniform_real_distribution<double> dist_y(frame.y1_, frame.y2_);

  for (int i = 0; i < tries; ++i)
  {
    double x = dist_x(gen);
    double y = dist_y(gen);
    if (PointInCircles(x, y, circles))
      points_in_area.fetch_add(1, std::memory_order_relaxed);
  }
}

void MonteCarloMethod(int fd, const ThreadInfo &thread_info, const std::unordered_map<std::string, Circle> &circles_map,
                      const std::unordered_map<std::string, std::vector<std::string>> &sets_map)
{
  auto                start        = std::chrono::steady_clock::now();
  const auto         &circle_names = sets_map.at(thread_info.set_name);
  std::vector<Circle> circles;
  circles.reserve(circle_names.size());
  for (const auto &name : circle_names)
    circles.push_back(circles_map.at(name));

  Frame frame{std::numeric_limits<int>::max(), std::numeric_limits<int>::max(), std::numeric_limits<int>::min(),
              std::numeric_limits<int>::min()};
  for (const auto &c : circles)
  {
    const auto f = defineFrame(c);
    frame.x1_    = std::min(frame.x1_, f.x1_);
    frame.y1_    = std::min(frame.y1_, f.y1_);
    frame.x2_    = std::max(frame.x2_, f.x2_);
    frame.y2_    = std::max(frame.y2_, f.y2_);
  }

  int threads          = thread_info.threads;
  int tries_total      = thread_info.tries;
  int tries_per_thread = tries_total / threads;
  int remainder        = tries_total % threads;

  std::atomic<int>         points_in_area{0};
  std::vector<std::thread> workers;
  workers.reserve(threads);

  for (int i = 0; i < threads; ++i)
  {
    int local_tries = tries_per_thread + (i == 0 ? remainder : 0);
    workers.emplace_back(CountPointsInUnion, std::ref(points_in_area), local_tries, thread_info.seed + i,
                         std::cref(circles), std::cref(frame));
  }

  for (auto &w : workers)
    w.join();

  double frame_area = (frame.x2_ - frame.x1_) * (frame.y2_ - frame.y1_);
  double area_union = frame_area * points_in_area.load() / static_cast<double>(tries_total);

  auto                                      end      = std::chrono::steady_clock::now();
  std::chrono::duration<double, std::milli> duration = end - start;

  Calc calc = {CalcStatus::COMPLETE, duration.count(), area_union};

  write(fd, &calc, sizeof(calc));
}

// ===================================================

void parseAreaOn(std::istringstream &iss, const std::unordered_map<std::string, Circle> &circles_map,
                 const std::unordered_map<std::string, std::vector<std::string>> &sets_map,
                 std::unordered_map<std::string, Calc> &calcs_map, std::unordered_map<std::string, int> &calc_fds_map,
                 std::unordered_map<std::string, pid_t> &calc_pids_map)
{
  std::string calc_name;
  int         seed = 0;
  std::string set_name;
  int         threads = 0;
  int         tries   = 0;
  if (!(iss >> calc_name >> seed >> set_name >> threads >> tries) || !iss.eof() ||
      calcs_map.find(calc_name) != calcs_map.end() || sets_map.find(set_name) == sets_map.end() || threads <= 0 ||
      tries <= 0)
  {
    invalid_command();
    return;
  }

  int pipe_fd[2];
  if (pipe(pipe_fd) == -1)
  {
    invalid_command();
    return;
  }

  pid_t pid = fork();
  if (pid < 0)
  {
    invalid_command();
    return;
  }

  if (pid == 0)
  {
    // CHILD
    close(pipe_fd[0]);
    ThreadInfo thread_info{seed, set_name, threads, tries};
    MonteCarloMethod(pipe_fd[1], thread_info, circles_map, sets_map);
    close(pipe_fd[1]);
    _exit(0);
  }
  else
  {
    // PARENT
    close(pipe_fd[1]);
    calc_fds_map[calc_name]  = pipe_fd[0];
    calc_pids_map[calc_name] = pid;
    calcs_map[calc_name]     = {CalcStatus::IN_PROCESS, 0, 0};
  }
}

void parseStatus(std::istringstream &iss, std::unordered_map<std::string, Calc> &calcs_map,
                 std::unordered_map<std::string, int>   &calc_fds_map,
                 std::unordered_map<std::string, pid_t> &calc_pids_map)
{
  std::string calc_name;
  if (!(iss >> calc_name) || !iss.eof() || calcs_map.find(calc_name) == calcs_map.end())
  {
    invalid_command();
    return;
  }
  if (calcs_map.at(calc_name).status_ == CalcStatus::IN_PROCESS)
  {
    int status = 0;
    if (waitpid(calc_pids_map.at(calc_name), &status, WNOHANG) > 0)
    {
      Calc calc{};
      read(calc_fds_map.at(calc_name), &calc, sizeof(calc));

      printCalc(calc_name, calc);
      calcs_map[calc_name] = std::move(calc);

      close(calc_fds_map.at(calc_name));
      calc_fds_map.erase(calc_name);
      calc_pids_map.erase(calc_name);
      return;
    }
    std::cout << calc_name << " <IN PROGRESS>\n";
    return;
  }
  printCalc(calc_name, calcs_map.at(calc_name));
}

void parseWait(std::istringstream &iss, std::unordered_map<std::string, Calc> &calcs_map,
               std::unordered_map<std::string, int>   &calc_fds_map,
               std::unordered_map<std::string, pid_t> &calc_pids_map)
{
  std::string calc_name;
  if (!(iss >> calc_name) || !iss.eof() || calcs_map.find(calc_name) == calcs_map.end())
  {
    invalid_command();
    return;
  }
  if (calcs_map.at(calc_name).status_ == CalcStatus::IN_PROCESS)
  {
    int status = 0;
    waitpid(calc_pids_map.at(calc_name), &status, 0);

    Calc calc{};
    read(calc_fds_map.at(calc_name), &calc, sizeof(calc));

    printCalc(calc_name, calc);
    calcs_map[calc_name] = std::move(calc);

    close(calc_fds_map.at(calc_name));
    calc_fds_map.erase(calc_name);
    calc_pids_map.erase(calc_name);
    return;
  }
  printCalc(calc_name, calcs_map.at(calc_name));
}

// ==================== MAIN =====================

int main()
{
  std::unordered_map<std::string, Circle>                   circles_map;
  std::unordered_map<std::string, std::vector<std::string>> sets_map;
  std::unordered_map<std::string, Calc>                     calcs_map;
  std::unordered_map<std::string, int>                      calc_fds_map;
  std::unordered_map<std::string, pid_t>                    calc_pids_map;

  std::string line;
  while (std::getline(std::cin, line))
  {
    if (line.empty())
      continue;

    std::istringstream iss(line);
    std::string        cmd;
    iss >> cmd;

    if (cmd == "circle")
      parseCircle(iss, circles_map);
    else if (cmd == "set")
      parseSet(iss, circles_map, sets_map);
    else if (cmd == "show")
      parseShow(iss, circles_map);
    else if (cmd == "showset")
      parseShowSet(iss, circles_map, sets_map);
    else if (cmd == "frame")
      parseFrame(iss, circles_map);
    else if (cmd == "frameset")
      parseFrameSet(iss, circles_map, sets_map);
    else if (cmd == "area-on")
      parseAreaOn(iss, circles_map, sets_map, calcs_map, calc_fds_map, calc_pids_map);
    else if (cmd == "status")
    {
      parseStatus(iss, calcs_map, calc_fds_map, calc_pids_map);
    }
    else if (cmd == "wait")
    {
      parseWait(iss, calcs_map, calc_fds_map, calc_pids_map);
    }
    else
      unknown_command();
  }
  return 0;
}