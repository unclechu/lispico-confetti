rec {
  commit = "5dba028c65a2fe37b09c84251610be6af0b2faf8";
  hash = "sha256:0vpiw3j66fk4y8rpl26cy4bqjd0772g2lcf8742z62rlbw5427xd";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
