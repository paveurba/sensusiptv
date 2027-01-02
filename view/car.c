/* car.c - whether the car drives. Its message tells a speed level and whether the driver's use of the screen is restricted. Nothing gives
 * the present value, and it comes only when something changes: until then the car counts
 * as standing, see player_is_parked(). (From Android Auto+, where this runs in a car.) */
#include "unit.h"

static void other(void *self, int a, int b) { (void)self; (void)a; (void)b; }
static void gone(void *self) { (void)self; }
static void speed(void *self, int level, int r)
{
  static int before = -1;
  (void)self;
  r = (r & 0xFF) != 0;
  if (before != level * 2 + r) LOG("[car] speed level %d, the driver is %s", level, r ? "restricted" : "free to use everything");
  before = level * 2 + r;
  player_parked(!r);
}
#define O (void *)other
static void *const calls[20] = { (void *)gone, O, (void *)speed, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O };      /* AbstractQVICIFHUInfoCallBack */
static const void *const listener[1] = { calls };

static void watch(void *unused)
{
  (void)unused;
  Sleep(1000);
  void *(*info)(void) = qvi("?GetInstance@QVICIFHUInfo@@SAPAV1@XZ");
  unsigned char (*listen)(void *, const void *) = qvi("?AddEventCallback@QVICIFHUInfo@@QAA_NPBVAbstractQVICIFHUInfoCallBack@@@Z");
  void *hu = info ? info() : 0;
  LOG("[car] the car's speed messages are heard: %d", hu && listen ? listen(hu, listener) & 0xFF : 0);
  for (;;) {
    DWORD m[8] = { 32 };
    GlobalMemoryStatus(m);
    LOG("[car] memory in use %u%%, free %u of %u kB, address space free %u kB", m[1], m[3] >> 10, m[2] >> 10, m[7] >> 10);
    player_is_parked();                                 /* notes a long stop before the clock can wrap, also with nothing on the screen */
    Sleep(120000);
  }
}
void car_start(void) { pl_thread_at(watch, 0, 252); }
