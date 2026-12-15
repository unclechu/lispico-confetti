rec {
  commit = "dc84ba79423321c2330a483b2da37d5182eb8f1b";
  hash = "sha256:12wxad53a3z89v7l4c0qxjn11f55pb8d6df40lz89pkv0n2lg9g0";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
