rec {
  commit = "6f065bc391fd4554cb4ae4a64fb4069d51be54a3";
  hash = "sha256:07dix5n5m0qnqymzms9npradldk2lnmdylqnk492mw3ymw3dxjxz";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
