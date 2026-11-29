let
  commit = "51513000c1fbe4d7349647715b5cf985cd93376a";
  hash = "sha256:0lr7xzdy8z1vvx8nhngfbqi3s6xhyknkljdmycwl1932jrcba8in";
in
builtins.fetchTarball {
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  sha256 = hash;
}
