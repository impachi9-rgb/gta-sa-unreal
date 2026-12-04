// Exercise the exact inline workflow script with metadata-only GitHub API doubles.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { test } = require('node:test');
const root = path.join(__dirname, '..');
const workflow = fs.readFileSync(path.join(root, '.github/workflows/backlog-review.yml'), 'utf8').replace(/\r\n/g, '\n');
const marker = '          script: |\n';
assert.ok(workflow.includes(marker));
const script = workflow.slice(workflow.indexOf(marker) + marker.length)
  .split('\n').map(line => line.startsWith('            ') ? line.slice(12) : line).join('\n');
const execute = new (Object.getPrototypeOf(async function() {}).constructor)('github', 'context', script);

async function run(options = {}) {
  const pr = { number: 7, draft: false, state: 'open', merged: false, body: 'Closes #42',
    user: { login: 'contributor' }, head: { repo: { id: 2 }, ref: 'feature', sha: 'abc' }, ...options.pr };
  const issue = { state: 'open', labels: ['claimed'], assignees: [{ login: 'contributor' }], ...options.issue };
  const calls = [];
  const methods = Object.fromEntries(['addAssignees', 'removeLabel', 'addLabels', 'createComment']
    .map(name => [name, async args => { calls.push([name, args]); }]));
  const github = {
    rest: {
      pulls: {
        list: async () => { throw new Error('use pagination'); },
        get: async args => { assert.equal(args.pull_number, 7); calls.push(['get', args]); return { data: pr }; },
      },
      issues: { get: async args => { assert.equal(args.issue_number, 42); return { data: issue }; }, ...methods },
    },
    paginate: async (method, args) => {
      assert.equal(method, github.rest.pulls.list);
      assert.equal(args.head, 'contributor:feature');
      assert.equal(args.state, 'all');
      calls.push(['list', args]);
      return [{ number: 7 }];
    },
  };
  const context = { repo: { owner: 'upstream', repo: 'project' }, eventName: 'workflow_run',
    payload: { workflow_run: { event: 'pull_request', head_branch: 'feature', head_sha: 'abc',
      head_repository: { id: 2, owner: { login: 'contributor' } }, pull_requests: [], ...options.source } } };
  if (options.manual) {
    context.eventName = 'workflow_dispatch';
    context.payload = { inputs: { pull_request: '7' } };
  }
  await execute(github, context);
  return calls;
}
const writes = calls => calls.filter(([name]) => !['get', 'list'].includes(name));
const labels = calls => calls.filter(([name]) => name === 'addLabels').flatMap(([, args]) => args.labels);

test('fork run with empty pull_requests resolves a fresh PR and moves claimed to review', async () => {
  const calls = await run();
  assert.deepEqual(labels(calls), ['in review']);
  assert.ok(calls.some(([name, args]) => name === 'removeLabel' && args.name === 'claimed'));
});
test('opened draft leaves a claim alone', async () => {
  assert.deepEqual(writes(await run({ pr: { draft: true } })), []);
});
test('converted draft restores the claim', async () => {
  const calls = await run({ pr: { draft: true }, issue: { labels: ['in review'] } });
  assert.deepEqual(labels(calls), ['claimed']);
});
test('closed unmerged PR restores the claim', async () => {
  assert.deepEqual(labels(await run({ pr: { state: 'closed' }, issue: { labels: ['in review'] } })), ['claimed']);
});
test('closed unassigned PR releases the issue', async () => {
  assert.deepEqual(labels(await run({ pr: { state: 'closed' }, issue: { labels: ['in review'], assignees: [] } })), ['free']);
});
test('merged PR does not reopen or relabel its issue', async () => {
  assert.deepEqual(writes(await run({ pr: { state: 'closed', merged: true } })), []);
});
test('fresh metadata takes precedence over a delayed source event', async () => {
  assert.deepEqual(labels(await run({ pr: { draft: true }, issue: { labels: ['in review'] } })), ['claimed']);
});
test('reused branch with another SHA or repository cannot change labels', async () => {
  for (const head of [{ repo: { id: 3 }, ref: 'feature', sha: 'abc' },
                      { repo: { id: 2 }, ref: 'feature', sha: 'newer' }]) {
    assert.deepEqual(writes(await run({ pr: { head } })), []);
  }
});
test('non-PR source workflows do nothing', async () => {
  assert.deepEqual(await run({ source: { event: 'push' } }), []);
});
test('HTML comments are not closing references; duplicate references write once', async () => {
  assert.deepEqual(writes(await run({ pr: { body: '<!-- Closes #42 -->' } })), []);
  assert.deepEqual(labels(await run({ pr: { body: 'Closes #42, fixes #42' } })), ['in review']);
});
test('unassigned issue is assigned to the PR author', async () => {
  assert.ok(writes(await run({ issue: { labels: ['free'], assignees: [] } }))
    .some(([name, args]) => name === 'addAssignees' && args.assignees[0] === 'contributor'));
});
test('closed issue and PR references are ignored', async () => {
  for (const issue of [{ state: 'closed' }, { pull_request: {} }]) {
    assert.deepEqual(writes(await run({ issue })), []);
  }
});
test('manual reconciliation reads the requested PR without guessing its branch', async () => {
  const calls = await run({ manual: true });
  assert.ok(!calls.some(([name]) => name === 'list'));
  assert.deepEqual(labels(calls), ['in review']);
});
test('write-enabled listener has no checkout, artifact or cache execution', () => {
  assert.ok(!/uses:.*(?:checkout|download-artifact|cache)@/.test(workflow));
  assert.ok(!workflow.includes('pull_request_target:'));
  assert.ok(workflow.includes('workflows: [PR model line]'));
});
