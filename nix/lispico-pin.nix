let
  commit = "a1f526b9ab5a28d7bc420f0a88de92de66a5e2cc";
  hash = "sha256:0m1chclgr4qdv611s5biyg0i9swiwih39hq218vwsf085wd95nx6";
in
builtins.fetchTarball {
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  sha256 = hash;
}
