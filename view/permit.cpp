/* permit.cpp - the window's side of the leave to go online: core/net/permit.h says what it is for. The address belongs to somebody's own
 * server, so it is not logged. */
#include "view.h"
#include "permit_view.h"

static stream_calls calls;
static PermitView pump;
static bool ready;

static void told(const char *text, const char *, int value) { LOG("[net] %s: %d", text, value); }

void permit_start()
{
  *(void **)&calls.instance = qvi("?GetInstance@QVICIFStreamCore@@SAPAV1@XZ");
  *(void **)&calls.set_on = qvi("?SetOnEventCallback@QVICIFStreamCore@@QAA_NPAVAbstractQVICIFStreamCoreCallback@@G@Z");
  *(void **)&calls.set_off = qvi("?SetOffEventCallback@QVICIFStreamCore@@QAA_NXZ");
  *(void **)&calls.connect = qvi("?RequestStreamConnection@QVICIFStreamCore@@QBA?AW4QVICIF_RES_TYPE@1@UQVICIF_Common_String@@GW4QVICIF_STREAM_TYPE@1@0@Z");
  *(void **)&calls.control = qvi("?RequestStreamControl@QVICIFStreamCore@@QBA?AW4QVICIF_RES_TYPE@1@W4QVICIF_CONTROL_TYPE@1@@Z");
  /* the framework knows an app by its run ID, which has to be the first argument the unit started us with */
  void *(*ids)() = 0;
  unsigned (*id)(void *) = 0;
  *(void **)&ids = qvi("?GetInstance@QVICIFQexecIdManager@@SAPAV1@XZ");
  *(void **)&id = qvi("?GetQexecId@QVICIFQexecIdManager@@QBAIXZ");
  void *o = ids && id ? ids() : 0;
  LOG("[net] StreamCore: %d %d %d %d %d, run ID 0x%x", calls.instance != 0, calls.set_on != 0, calls.set_off != 0, calls.connect != 0, calls.control != 0, o ? id(o) : 0);
  bool all = calls.instance && calls.set_on && calls.set_off && calls.connect && calls.control;
  pump.init(&g_permit, all ? &calls : 0, "the unit has no StreamCore", told);
  ready = true;
}
void permit_beat() { if (ready) pump.tick(GetTickCount()); }
void permit_stop() { if (ready) pump.close(); }
