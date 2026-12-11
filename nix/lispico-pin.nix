rec {
  commit = "3f412f47eff12a51b41265186c696fad2eab68b7";
  hash = "sha256:0j1q5mikwjlknglwj0vjjmq70ll3mhm0nnv11falpj9m2fg4gk1h";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
