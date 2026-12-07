rec {
  commit = "27b4168820ba3d543b4e20d8f73ed7fc97f03ef7";
  hash = "sha256:1i7n1kf5als3p38p9896qdwf0p48hw26d4cnmlraqp4vmwxg592c";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
