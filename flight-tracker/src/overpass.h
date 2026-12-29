// Streaming parser for the Overpass JSON the road fetcher requests:
//   {"elements":[{"type":"way","id":1,
//                 "geometry":{"type":"LineString","coordinates":[[lon,lat],...]},
//                 "tags":{"highway":"primary"}} ...]}
// Extra fields and any key order inside an element are tolerated, as are arbitrary chunk
// boundaries. Ways whose coordinates exceed kMaxPoints are skipped. Pure logic, host-tested.
#pragma once

#include <cstddef>
#include <cstdint>

#include "roadcodec.h"

class OverpassParser {
 public:
  // Called once per complete way with highway class (0 = motorway/trunk, 1 = primary). The
  // point buffer is reused after the call and may be modified by the callback.
  using WayFn = void (*)(void* ctx, uint8_t cls, roads::GeoPoint* pts, size_t n);

  OverpassParser(WayFn onWay, void* ctx);
  void reset();
  void feed(const char* data, size_t len);
  // True when a complete JSON document was read (elements array and root object closed).
  bool finish() const { return sawElementsEnd_ && sawRootEnd_; }

  uint32_t waysEmitted() const { return waysEmitted_; }
  uint32_t waysSkipped() const { return waysSkipped_; }

 private:
  enum class Tok : uint8_t { BeginObj, EndObj, BeginArr, EndArr, Colon, Comma, String, Number, Other };
  enum class LState : uint8_t { Start, String, StringEsc, StringUni, Number, Literal };
  enum CtxKind : uint8_t { CRoot, CElements, CElement, CGeometry, CCoords, CPair, CTags, CSkipObj, CSkipArr };
  struct Ctx {
    uint8_t kind = CSkipObj;
    uint8_t expect = 0;  // objects: 0 key, 1 colon, 2 value, 3 after value
    uint8_t aux = 0;     // CPair: 0 next number is lon, 1 next number is lat
    char key[20] = {0};
  };

  void emit(Tok tok);
  void handleString();
  void onBeginObj();
  void onBeginArr();
  void onEndObj();
  void onEndArr();
  void onColon();
  void onComma();
  void onNumber();
  void onOther();
  void finalizeElement();
  Ctx& top() { return stack_[depth_ - 1]; }
  void append(char c);

  WayFn onWay_;
  void* ctx_;

  // Tokenizer.
  LState ls_ = LState::Start;
  char buf_[40] = {0};
  uint8_t bufLen_ = 0;
  uint8_t uniLeft_ = 0;

  // Document state.
  Ctx stack_[12];
  int depth_ = 0;
  int8_t hwClass_ = -1;
  bool overflow_ = false;
  size_t npts_ = 0;
  float lonTmp_ = 0.0f;
  bool sawElements_ = false;
  bool sawElementsEnd_ = false;
  bool sawRootEnd_ = false;
  uint32_t waysEmitted_ = 0;
  uint32_t waysSkipped_ = 0;

  roads::GeoPoint pts_[roads::kMaxWayPoints];
};
