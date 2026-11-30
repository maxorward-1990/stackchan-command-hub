#include "FaceImagePolicy.h"
#include <cassert>
#include <string>
using namespace FaceImagePolicy;
int main() {
  assert(kFaceCount == 10 && kFaceCount <= 16);
  assert(index("neutral") == 0 && index("sleep") == kFaceCount - 1 && index("angry") >= 0 && index("speaking") >= 0);
  assert(index("Happy") == -1 && index("") == -1 && index(nullptr) == -1 && index("../x") == -1);
  char p[32];
  assert(path(index("happy"), false, p, sizeof p) && std::string(p) == "/faces/happy.jpg");
  assert(path(index("sleep"), true, p, sizeof p) && std::string(p) == "/faces/sleep.part");
  assert(!path(-1, false, p, sizeof p) && !path(kFaceCount, false, p, sizeof p) && !path(0, false, p, 8));

  assert(chunk(1000, 0, 100, 0, 75) == Chunk::Ok);
  assert(chunk(1000, 75, 100, 75, 75) == Chunk::Ok);
  assert(chunk(1000, 75, 100, 0, 75) == Chunk::WrongOffset);
  assert(chunk(100, 50, 100, 50, 75) == Chunk::PastTotal);
  assert(chunk(kMaxBytes + 1, 0, 100, 0, 75) == Chunk::Invalid);
  assert(chunk(3, 0, 4, 0, 3) == Chunk::Invalid);
  assert(chunk(1000, -1, 100, 0, 75) == Chunk::Invalid);
  assert(chunk(1000, 0, 0, 0, 0) == Chunk::Invalid && chunk(1000, 0, kChunkBase64Max + 1, 0, 75) == Chunk::Invalid);
  assert(kChunkBytes == 3072);

  const uint8_t ok[] = {0xFF, 0xD8, 0x00, 0x11, 0xFF, 0xD9};
  const uint8_t noEnd[] = {0xFF, 0xD8, 0x00, 0x11, 0x00, 0x00};
  const uint8_t png[] = {0x89, 0x50, 0x4E, 0x47, 0xFF, 0xD9};
  assert(validJpeg(ok, sizeof ok) && !validJpeg(noEnd, sizeof noEnd) && !validJpeg(png, sizeof png));
  assert(!validJpeg(ok, 3) && !validJpeg(nullptr, 6) && !validJpeg(ok, kMaxBytes + 1));

  const uint16_t present = (1u << index("happy")) | (1u << index("sleep"));
  assert(shown(present, index("happy")) == index("happy") && shown(present, index("sleep")) == index("sleep"));
  assert(shown(present, index("neutral")) == -1 && shown(present, -1) == -1 && shown(0xFFFF, kFaceCount) == -1);
  return 0;
}
