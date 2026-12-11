// Read the ABI with the validator and memory accounting from the measured revision.
import {readFile} from "node:fs/promises";
import {resolve} from "node:path";
import {pathToFileURL} from "node:url";

const [root, ...files] = process.argv.slice(2);
const {checkModule, moduleMemory} = await import(pathToFileURL(resolve(root, "web/module-library.js")));
const metrics = {};
for (const file of files) {
  const bytes = await readFile(resolve(root, file));
  checkModule(bytes);
  metrics[file] = moduleMemory(bytes);
}
console.log(JSON.stringify(metrics));
