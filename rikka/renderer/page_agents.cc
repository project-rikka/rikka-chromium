#include "rikka/renderer/page_agents.h"

#include "rikka/renderer/page_filter_agent.h"
#include "rikka/renderer/page_script_agent.h"

namespace rikka {

void CreatePageAgents(content::RenderFrame* frame) {
  PageFilterAgent::Create(frame);
  PageScriptAgent::Create(frame);
}

bool RunPageAgentsAtStart(content::RenderFrame* frame) {
  return PageFilterAgent::RunScripts(frame) && PageScriptAgent::RunAtStart(frame);
}

bool RunPageAgentsAtEnd(content::RenderFrame* frame) {
  return PageScriptAgent::RunAtEnd(frame);
}

}  // namespace rikka
