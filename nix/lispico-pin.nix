rec {
  commit = "9d71b61e975141da123fad41a05dda2b121801e4";
  hash = "sha256:04f1qw4hnfkms2bp9lhij968xpx66dm034f92fndryknj0iysx61";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
