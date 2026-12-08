rec {
  commit = "de96dbd35aa39693867d3e2fc5ef5682f38a4e40";
  hash = "sha256:1rn66cqdxzi6ldh47q3slhhika59x3vbmfs1x1grydp52ccjfmlp";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
