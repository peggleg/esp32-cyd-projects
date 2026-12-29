#include "overpass.h"

#include <cstdlib>
#include <cstring>

OverpassParser::OverpassParser(WayFn onWay, void* ctx) : onWay_(onWay), ctx_(ctx) { reset(); }

void OverpassParser::reset() {
  ls_ = LState::Start;
  bufLen_ = 0;
  uniLeft_ = 0;
  depth_ = 0;
  hwClass_ = -1;
  overflow_ = false;
  npts_ = 0;
  lonTmp_ = 0.0f;
  sawElements_ = false;
  sawElementsEnd_ = false;
  sawRootEnd_ = false;
  waysEmitted_ = 0;
  waysSkipped_ = 0;
}

void OverpassParser::append(char c) {
  if (bufLen_ + 1 < sizeof(buf_)) buf_[bufLen_++] = c;
}

void OverpassParser::feed(const char* data, size_t len) {
  const uint8_t* p = reinterpret_cast<const uint8_t*>(data);
  size_t i = 0;
  while (i < len) {
    const char c = static_cast<char>(p[i]);
    switch (ls_) {
      case LState::Start:
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
          ++i;
        } else if (c == '{') {
          ++i;
          emit(Tok::BeginObj);
        } else if (c == '}') {
          ++i;
          emit(Tok::EndObj);
        } else if (c == '[') {
          ++i;
          emit(Tok::BeginArr);
        } else if (c == ']') {
          ++i;
          emit(Tok::EndArr);
        } else if (c == ':') {
          ++i;
          emit(Tok::Colon);
        } else if (c == ',') {
          ++i;
          emit(Tok::Comma);
        } else if (c == '"') {
          ++i;
          bufLen_ = 0;
          ls_ = LState::String;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
          bufLen_ = 0;
          append(c);
          ls_ = LState::Number;
          ++i;
        } else if (c == 't' || c == 'f' || c == 'n') {
          ls_ = LState::Literal;
          ++i;
        } else {
          ++i;  // unexpected byte: ignore
        }
        break;

      case LState::String:
        ++i;
        if (c == '"') {
          buf_[bufLen_] = 0;
          ls_ = LState::Start;
          handleString();
        } else if (c == '\\') {
          ls_ = LState::StringEsc;
        } else {
          append(c);
        }
        break;

      case LState::StringEsc:
        ++i;
        if (c == 'u') {
          uniLeft_ = 4;
          ls_ = LState::StringUni;
        } else {
          char m = c;
          if (c == 'n') m = '\n';
          else if (c == 't') m = '\t';
          else if (c == 'r') m = '\r';
          else if (c == 'b') m = '\b';
          else if (c == 'f') m = '\f';
          append(m);
          ls_ = LState::String;
        }
        break;

      case LState::StringUni:
        ++i;
        if (--uniLeft_ == 0) ls_ = LState::String;
        break;

      case LState::Number:
        if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') {
          append(c);
          ++i;
        } else {
          buf_[bufLen_] = 0;
          ls_ = LState::Start;
          onNumber();
          // delimiter is handled again in Start state
        }
        break;

      case LState::Literal:
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
          ++i;
        } else {
          ls_ = LState::Start;
          onOther();
        }
        break;
    }
  }
}

void OverpassParser::emit(Tok tok) {
  switch (tok) {
    case Tok::BeginObj: onBeginObj(); break;
    case Tok::EndObj: onEndObj(); break;
    case Tok::BeginArr: onBeginArr(); break;
    case Tok::EndArr: onEndArr(); break;
    case Tok::Colon: onColon(); break;
    case Tok::Comma: onComma(); break;
    default: break;
  }
}

void OverpassParser::handleString() {
  if (depth_ <= 0) return;
  Ctx& t = top();
  const bool isObj = t.kind == CRoot || t.kind == CElement || t.kind == CGeometry || t.kind == CTags ||
                     t.kind == CSkipObj;
  if (!isObj) return;
  if (t.expect == 0) {
    std::strncpy(t.key, buf_, sizeof(t.key) - 1);
    t.key[sizeof(t.key) - 1] = 0;
    t.expect = 1;
  } else if (t.expect == 2) {
    if (t.kind == CTags && std::strcmp(t.key, "highway") == 0) {
      if (std::strcmp(buf_, "motorway") == 0 || std::strcmp(buf_, "trunk") == 0) hwClass_ = 0;
      else if (std::strcmp(buf_, "primary") == 0) hwClass_ = 1;
      else hwClass_ = -1;
    }
    t.expect = 3;
  }
}

void OverpassParser::onBeginObj() {
  if (depth_ >= 12) return;
  uint8_t kind = CSkipObj;
  if (depth_ == 0) {
    kind = CRoot;
  } else {
    Ctx& parent = top();
    if (parent.kind == CElements) {
      kind = CElement;
      hwClass_ = -1;
      overflow_ = false;
      npts_ = 0;
      lonTmp_ = 0.0f;
    } else if (parent.kind == CElement) {
      if (std::strcmp(parent.key, "geometry") == 0) kind = CGeometry;
      else if (std::strcmp(parent.key, "tags") == 0) kind = CTags;
    }
    if (parent.kind == CRoot || parent.kind == CElement || parent.kind == CGeometry || parent.kind == CTags ||
        parent.kind == CSkipObj) {
      parent.expect = 3;
    }
  }
  Ctx& c = stack_[depth_++];
  c = Ctx{};
  c.kind = kind;
  c.expect = 0;
}

void OverpassParser::onBeginArr() {
  if (depth_ >= 12) return;
  uint8_t kind = CSkipArr;
  if (depth_ > 0) {
    Ctx& parent = top();
    if (parent.kind == CRoot && std::strcmp(parent.key, "elements") == 0) {
      kind = CElements;
      sawElements_ = true;
      sawElementsEnd_ = false;
    } else if (parent.kind == CGeometry && std::strcmp(parent.key, "coordinates") == 0) {
      kind = CCoords;
    } else if (parent.kind == CCoords) {
      kind = CPair;
    }
    if (parent.kind == CRoot || parent.kind == CElement || parent.kind == CGeometry || parent.kind == CTags ||
        parent.kind == CSkipObj) {
      parent.expect = 3;
    }
  }
  Ctx& c = stack_[depth_++];
  c = Ctx{};
  c.kind = kind;
}

void OverpassParser::onEndObj() {
  if (depth_ <= 0) return;
  Ctx& t = top();
  if (t.kind == CElement) finalizeElement();
  else if (t.kind == CRoot) sawRootEnd_ = true;
  if (t.kind != CElements && t.kind != CCoords && t.kind != CPair && t.kind != CSkipArr) depth_--;
}

void OverpassParser::onEndArr() {
  if (depth_ <= 0) return;
  Ctx& t = top();
  if (t.kind == CElements) sawElementsEnd_ = true;
  if (t.kind == CElements || t.kind == CCoords || t.kind == CPair || t.kind == CSkipArr) depth_--;
}

void OverpassParser::onColon() {
  if (depth_ <= 0) return;
  Ctx& t = top();
  if (t.kind == CRoot || t.kind == CElement || t.kind == CGeometry || t.kind == CTags || t.kind == CSkipObj) {
    t.expect = 2;
  }
}

void OverpassParser::onComma() {
  if (depth_ <= 0) return;
  Ctx& t = top();
  if (t.kind == CRoot || t.kind == CElement || t.kind == CGeometry || t.kind == CTags || t.kind == CSkipObj) {
    t.expect = 0;
    t.key[0] = 0;
  }
}

void OverpassParser::onNumber() {
  if (depth_ <= 0) return;
  Ctx& t = top();
  const float v = static_cast<float>(std::strtod(buf_, nullptr));
  if (t.kind == CPair) {
    if (t.aux == 0) {
      lonTmp_ = v;
      t.aux = 1;
    } else {
      if (npts_ < roads::kMaxWayPoints) {
        pts_[npts_].lat = v;
        pts_[npts_].lon = lonTmp_;
        npts_++;
      } else {
        overflow_ = true;
      }
      t.aux = 0;
    }
  } else if (t.expect == 2) {
    t.expect = 3;
  }
}

void OverpassParser::onOther() {
  if (depth_ <= 0) return;
  Ctx& t = top();
  if (t.kind == CRoot || t.kind == CElement || t.kind == CGeometry || t.kind == CTags || t.kind == CSkipObj) {
    if (t.expect == 2) t.expect = 3;
  }
}

void OverpassParser::finalizeElement() {
  if (hwClass_ >= 0 && !overflow_ && npts_ >= 2) {
    waysEmitted_++;
    if (onWay_) onWay_(ctx_, static_cast<uint8_t>(hwClass_), pts_, npts_);
  } else if (hwClass_ >= 0) {
    waysSkipped_++;
  }
  hwClass_ = -1;
  overflow_ = false;
  npts_ = 0;
  lonTmp_ = 0.0f;
}
