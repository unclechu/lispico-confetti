rec {
  commit = "8674c90e63949b958ea3e055612d55282ba45996";
  hash = "sha256:15dhqgiq7clyn88qmkwm004hlinrli04l9glqy5y8swpc6cplgvg";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
