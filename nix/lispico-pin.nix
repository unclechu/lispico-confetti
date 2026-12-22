rec {
  commit = "4267b72c26337d4e034ddccb97280a7fdf7bb0b6";
  hash = "sha256:0k1zbmrnz1ixbw1zksychz0bflmxgbcn12iz0f36px99i7awahp9";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
