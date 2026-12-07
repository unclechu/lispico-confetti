rec {
  commit = "b18d71cca54274abf2407ec6c72bb68c731dcd68";
  hash = "sha256:0qdzl6sf35zsra766khhfm7qakzfh1vn9qa3bklvznp2r68f4a6y";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
