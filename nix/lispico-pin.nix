rec {
  commit = "2befa71adfd140a41544a6849a066104cb3790d8";
  hash = "sha256:09x4j1shhbzi2m6brnsy9jckhr51mggprvvshqcc5a484cz3r3zm";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
