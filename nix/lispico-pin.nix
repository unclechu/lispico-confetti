rec {
  commit = "75958d48c50130e4cda5b83800525e7dca92fda5";
  hash = "sha256:0z751kwwhzzp86ws9sba6y2szlkc2mls8pa8gk3j4z07210vkiz3";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
