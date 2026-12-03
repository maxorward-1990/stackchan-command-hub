#include "ProfilePolicy.h"
#include <cassert>
#include <string>
using namespace ProfilePolicy;
using FaceImagePolicy::Chunk;
int main() {
  assert(validId("desk") && validId("0f8c2b1e-3d4a-4b5c-9d6e-7f8091a2b3c4") && validId("My_Profile-2"));
  assert(!validId("") && !validId(nullptr) && !validId("../x") && !validId("a/b") && !validId("a.json") && !validId("a b"));
  assert(!validId("0f8c2b1e-3d4a-4b5c-9d6e-7f8091a2b3c4x"));
  char p[64];
  assert(jsonPath("desk", false, p, sizeof p) && std::string(p) == "/profiles/desk.json");
  assert(jsonPath("desk", true, p, sizeof p) && std::string(p) == "/profiles/desk.part");
  assert(!jsonPath("../x", false, p, sizeof p) && !jsonPath("desk", false, p, 10));
  assert(faceDir("desk", p, sizeof p) && std::string(p) == "/profiles/desk");
  char fp[80];
  assert(FaceImagePolicy::path("/profiles/desk", FaceImagePolicy::index("happy"), false, fp, sizeof fp) && std::string(fp) == "/profiles/desk/happy.jpg");
  assert(FaceImagePolicy::path(FaceImagePolicy::index("happy"), false, fp, sizeof fp) && std::string(fp) == "/faces/happy.jpg");

  char id[40];
  assert(idFromFile("desk.json", id, sizeof id) && std::string(id) == "desk");
  assert(idFromFile("/profiles/abc-1.json", id, sizeof id) && std::string(id) == "abc-1");
  assert(!idFromFile("desk.part", id, sizeof id) && !idFromFile(".json", id, sizeof id) && !idFromFile("desk", id, sizeof id));
  assert(!idFromFile("a b.json", id, sizeof id) && !idFromFile("desk.json", id, 4));

  assert(checkFields("Michael", 10, 0, true, true) == nullptr);
  assert(std::string(checkFields("", 10, 0, true, true)) == "invalid_name");
  assert(std::string(checkFields("12345678901234567890123456789012345678901", 0, 0, true, true)) == "invalid_name");
  assert(std::string(checkFields("A", kPromptMax + 1, 0, true, true)) == "invalid_system");
  assert(std::string(checkFields("A", 0, 0, false, true)) == "invalid_system");
  assert(std::string(checkFields("A", 0, kPromptMax + 1, true, true)) == "invalid_persona");

  assert(chunk(10000, 0, 4096, 0, 3072) == Chunk::Ok);
  assert(chunk(10000, 3072, 4096, 3072, 3072) == Chunk::Ok);
  assert(chunk(10000, 3072, 4096, 0, 3072) == Chunk::WrongOffset);
  assert(chunk(1000, 0, 4096, 0, 3072) == Chunk::PastTotal);
  assert(chunk(kMaxJsonBytes + 1, 0, 100, 0, 75) == Chunk::Invalid && chunk(1, 0, 4, 0, 1) == Chunk::Invalid);
  assert(chunk(1000, 0, 4097, 0, 75) == Chunk::Invalid && chunk(1000, -1, 4, 0, 3) == Chunk::Invalid);

  const char* names[] = {"Michael Scott", "Skrivbordsassistent", "Lekfull kompis", "Teknisk rådgivare"};
  assert(findByName(names, 4, "michael scott") == 0);
  assert(findByName(names, 4, "Michael") == 0);
  assert(findByName(names, 4, "Teknisk Rådgivare") == 3);
  assert(findByName(names, 4, "kompis") == 2);
  assert(findByName(names, 4, "x") == -1 && findByName(names, 4, "pirat") == -1);
  const char* dup[] = {"Kompis ett", "Kompis två"};
  assert(findByName(dup, 2, "kompis") == -1);
  return 0;
}
