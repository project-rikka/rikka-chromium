#ifndef RIKKA_RENDERER_PAGE_AGENTS_H_
#define RIKKA_RENDERER_PAGE_AGENTS_H_

namespace content {
class RenderFrame;
}  // namespace content

namespace rikka {

// What //chrome/renderer tells of a frame: that it is there, that its document got a root, and that it was parsed.
// The latter two return whether the document is still there after scripts ran.
void CreatePageAgents(content::RenderFrame* frame);
bool RunPageAgentsAtStart(content::RenderFrame* frame);
bool RunPageAgentsAtEnd(content::RenderFrame* frame);

}  // namespace rikka

#endif  // RIKKA_RENDERER_PAGE_AGENTS_H_
