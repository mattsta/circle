#pragma once
#include <math.h>
#include <stdio.h>
#include "CircleBikeModel.h"

namespace circle { namespace bike {
constexpr uint16_t Black = 0x0842, White = 0xFFFF, Muted = 0x9D16;
constexpr uint16_t Blue = 0x57BF, Green = 0x6FE8, Orange = 0xFC25, Track = 0x2967;

template<class Canvas>
void centered(Canvas& canvas, const char* text, int y, int size, uint16_t color = White) {
  canvas.setTextSize(size);
  canvas.setTextColor(color, Black);
  canvas.setCursor(120 - int(strlen(text)) * 3 * size, y);
  canvas.print(text);
}

inline const char* sourceName(Mode mode) {
  const char* labels[]{"WIRED", "REMOTE", "SEND", "DEMO"};
  return labels[uint16_t(mode)];
}

template<class Canvas>
void renderExitDemo(Canvas& canvas) {
  canvas.fillScreen(Black);
  centered(canvas, "DEMO", 37, 2, Blue);
  centered(canvas, "EXIT DEMO", 83, 3);
  centered(canvas, "CLICK TO EXIT", 132, 2, Green);
  centered(canvas, "HOLD TO GO BACK", 174, 2, Muted);
}

inline void duration(char* out, size_t size, uint64_t ms) {
  const unsigned long seconds = (ms / 1000 > 359999 ? 359999 : ms / 1000);
  if (seconds >= 3600) snprintf(out, size, "%lu:%02lu:%02lu", seconds / 3600, seconds / 60 % 60, seconds % 60);
  else snprintf(out, size, "%02lu:%02lu", seconds / 60, seconds % 60);
}

template<class Canvas>
void progress(Canvas& canvas, float fraction, uint16_t color) {
  for (int i = 0; i < 48; ++i) {
    const float angle = (-150.f + i * 300.f / 47.f) * .017453293f;
    canvas.fillCircle(120 + int(112 * sinf(angle)), 120 - int(112 * cosf(angle)),
                      2, i + 1 <= fraction * 48 ? color : Track);
  }
}

inline float pointValue(const Point& point, Page page) {
  return page == Page::Distance ? point.km : page == Page::Calories ? point.kcal : point.rpm;
}

template<class Canvas>
void sparkline(Canvas& canvas, const Ride& ride, Page page, uint16_t color) {
  constexpr int left = 56, width = 128, bottom = 173, height = 19;
  float low = INFINITY, high = -INFINITY;
  for (uint8_t i = 0; i < ride.points(); ++i) {
    const Point& point = ride.point(i);
    if (!point.available) continue;
    const float value = pointValue(point, page);
    low = fminf(low, value);
    high = fmaxf(high, value);
  }
  canvas.drawLine(left, bottom + 2, left + width, bottom + 2, Track);
  int x = 0, y = 0;
  bool previous = false;
  for (uint8_t i = 0; i < ride.points(); ++i) {
    const Point& point = ride.point(i);
    if (!point.available) { previous = false; continue; }
    const int nextX = left + width - (ride.points() - 1 - i) * width / (Ride::HistorySize - 1);
    const float value = pointValue(point, page);
    const int nextY = bottom - int(high > low ? height * (value - low) / (high - low) : height / 2);
    if (previous) canvas.drawLine(x, y, nextX, nextY, color);
    else canvas.fillCircle(nextX, nextY, 1, color);
    x = nextX;
    y = nextY;
    previous = true;
  }
}

template<class Canvas>
void renderRide(Canvas& canvas, const Settings& settings, const Ride& ride, Page page,
                float rpm, bool available, const char* status) {
  canvas.fillScreen(Black);
  char value[24], label[24], detail[24];
  const char* titles[PageCount]{"TIME", "SPEED", "CADENCE", "DISTANCE", "CALORIES"};
  uint16_t color = Blue;
  float fraction = 0;
  const float meters = settings.metersPerTurn(), km = ride.km(settings), kcal = ride.kcal(settings);
  const bool caloriesSet = settings.caloriesAvailable();
  switch (page) {
    case Page::Time: {
      const uint64_t goal = uint64_t(settings.values[Settings::TimeGoal]) * 60000;
      duration(value, sizeof(value), ride.elapsedMs);
      snprintf(label, sizeof(label), "ELAPSED");
      if (goal && ride.elapsedMs < goal) {
        char remaining[12];
        duration(remaining, sizeof(remaining), goal - ride.elapsedMs + 999);
        snprintf(detail, sizeof(detail), "%s LEFT", remaining);
      } else snprintf(detail, sizeof(detail), "%s", goal ? "GOAL MET" : "");
      if (goal) fraction = float(ride.elapsedMs) / goal;
      break;
    }
    case Page::Speed:
    case Page::Cadence: {
      const bool showSpeed = page == Page::Speed && meters > 0;
      if (!available) snprintf(value, sizeof(value), "--");
      else snprintf(value, sizeof(value), showSpeed ? "%.1f" : "%.0f", showSpeed ? settings.speedKmh(rpm) : rpm);
      snprintf(label, sizeof(label), "%s", showSpeed ? "VIRTUAL KM/H" : "RPM");
      const Pace pace = available ? settings.pace(rpm) : Pace::Unset;
      const int target = settings.values[Settings::Cadence], width = settings.values[Settings::Width];
      if (pace != Pace::Unset) {
        color = pace == Pace::InRange ? Green : Orange;
        const char* cue = pace == Pace::Below ? "BELOW" : pace == Pace::Above ? "ABOVE" : "IN RANGE";
        if (showSpeed) snprintf(detail, sizeof(detail), "%.0f RPM / %s", rpm, cue);
        else snprintf(detail, sizeof(detail), "%s", cue);
        fraction = rpm / (target + width);
      } else if (showSpeed && available) snprintf(detail, sizeof(detail), "%.0f RPM", rpm);
      else if (target && available) snprintf(detail, sizeof(detail), "TARGET %d-%d", target > width ? target - width : 0, target + width);
      else detail[0] = '\0';
      break;
    }
    case Page::Distance: {
      const float goal = settings.values[Settings::DistanceGoal] / 10.f;
      if (meters) snprintf(value, sizeof(value), "%.2f", km);
      else snprintf(value, sizeof(value), "%llu", static_cast<unsigned long long>(ride.turns));
      snprintf(label, sizeof(label), "%s", meters ? "VIRTUAL KM" : "PEDAL TURNS");
      if (goal && meters && km < goal) snprintf(detail, sizeof(detail), "%.2f KM LEFT", ceilf((goal - km) * 100) / 100);
      else snprintf(detail, sizeof(detail), "%s", !meters ? "SET M/TURN" : goal ? "GOAL MET" : "");
      if (goal && meters) fraction = km / goal;
      break;
    }
    case Page::Calories: {
      const int goal = settings.values[Settings::CalorieGoal];
      if (caloriesSet) snprintf(value, sizeof(value), "%.1f", kcal);
      else snprintf(value, sizeof(value), "--");
      snprintf(label, sizeof(label), "%s", settings.consoleCalories() ? "CONSOLE EST. KCAL" : "EST. ACTIVE KCAL");
      if (goal && caloriesSet && kcal < goal) snprintf(detail, sizeof(detail), "%.0f KCAL LEFT", ceilf(goal - kcal));
      else if (!caloriesSet) snprintf(detail, sizeof(detail), "%s", settings.effort() == EffortLevel::Off ?
                                    "CALORIES OFF" : "SET RIDER MASS");
      else snprintf(detail, sizeof(detail), "%s", goal ? "GOAL MET" : "");
      if (goal && caloriesSet) fraction = kcal / goal;
      break;
    }
    case Page::Count: return;
  }
  progress(canvas, fraction, color);
  centered(canvas, titles[uint8_t(page)], 37, 2, color);
  const size_t length = strlen(value);
  centered(canvas, value, 66, length <= 6 ? 4 : length <= 9 ? 3 : length <= 15 ? 2 : 1);
  centered(canvas, label, 106, 2, Muted);
  centered(canvas, detail, 133, 2);
  if (page == Page::Speed || page == Page::Cadence ||
      (page == Page::Distance && meters) || (page == Page::Calories && caloriesSet))
    sparkline(canvas, ride, page, color);
  centered(canvas, status, 188, 2, color);
  for (int i = 0; i < PageCount; ++i)
    canvas.fillCircle(120 + 12 * i - 6 * (PageCount - 1), 214, 2, i == int(page) ? White : Track);
}
}} // namespace circle::bike
